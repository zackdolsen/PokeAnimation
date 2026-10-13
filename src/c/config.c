#include <pebble.h>
#include "config.h"
#include "message_keys.auto.h"
#include "status.h"

static PokemonConfig s_pokemon = {
  .selected_index = 0,
  .resource_id = RESOURCE_ID_Victini,
  .x_offset = -14,
  .y_offset = -12,
};

static const PokemonConfig s_default_dynamic_pokemon = {
  .selected_index = 0,
  .resource_id = RESOURCE_ID_Victini,
  .x_offset = -14,
  .y_offset = -12,
};

static const PokemonConfig s_pokemon_options[] = {
  { .selected_index = 0, .resource_id = RESOURCE_ID_Victini, .x_offset = -14, .y_offset = -12 },
  { .selected_index = 1, .resource_id = RESOURCE_ID_Victini, .x_offset = -10, .y_offset = -6  },
  { .selected_index = 2, .resource_id = RESOURCE_ID_Victini, .x_offset = -12, .y_offset = -10 },
  { .selected_index = 3, .resource_id = RESOURCE_ID_Victini, .x_offset = -12, .y_offset = -8  },
};

static const char * const s_pokemon_names[] = {
  "Victini",
  "Togekiss",
  "Oshowatt",
  "Snivy",
};

#define PERSIST_KEY_SELECTED_POKEMON 1
#define PERSIST_KEY_DOWNLOADED_IMAGE 2
#define PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE 3
#define FRAME_STORE_MAGIC 0x504F4B45u
#define IMAGE_STORE_MAGIC 0x504F4B49u
#define STORAGE_FORMAT_VERSION 2
#define STORAGE_STATE_STAGING 1
#define STORAGE_STATE_READY 2
#define FRAME_DATA_KEY_BASE 0x10000000u
#define IMAGE_DATA_KEY_BASE 0x30000000u
#define FRAME_META_KEY_BASE 0x40000000u
#define STORAGE_BLOCK_SIZE PERSIST_DATA_MAX_LENGTH
#define MAX_STORAGE_BLOCKS 4096u

typedef struct {
  uint32_t magic;
  uint16_t frame_count;
  uint8_t selected_index;
  uint8_t version;
  uint8_t state;
} FrameStoreHeader;

typedef struct {
  uint32_t size;
  uint32_t delay;
} FrameStoreInfo;

typedef struct {
  uint32_t magic;
  uint32_t size;
  uint8_t selected_index;
  uint8_t version;
  uint8_t state;
} ImageStoreHeader;

static const size_t s_pokemon_count = sizeof(s_pokemon_options) / sizeof(s_pokemon_options[0]);
static PokemonSelectedHandler s_selection_handler = NULL;
static uint8_t s_frame_pokemon_index = UINT8_MAX;
static uint8_t s_pending_selected_index = UINT8_MAX;
static uint8_t s_image_pokemon_index = UINT8_MAX;
static bool s_has_cached_download = false;

static uint32_t prv_frame_data_key(uint16_t frame_index, uint32_t block_index) {
  return FRAME_DATA_KEY_BASE + (uint32_t)frame_index * MAX_STORAGE_BLOCKS + block_index;
}

static uint32_t prv_frame_meta_key(uint16_t frame_index) {
  return FRAME_META_KEY_BASE + frame_index;
}

static uint32_t prv_image_data_key(uint32_t block_index) {
  return IMAGE_DATA_KEY_BASE + block_index;
}

static uint8_t *s_image_buffer = NULL;
static size_t s_image_size = 0;
static size_t s_image_received = 0;
static uint32_t s_image_chunk_total = 0;

static uint16_t s_frame_count = 0;
static uint8_t **s_frame_data = NULL;
static size_t *s_frame_size = NULL;
static size_t *s_frame_received = NULL;
static uint32_t *s_frame_delay = NULL;
static bool *s_frame_complete = NULL;
static uint16_t s_frame_complete_count = 0;
static bool s_frame_sequence_ready = false;
static char s_download_progress_text[32];

static void prv_set_download_percent(uint8_t percent) {
  if (percent > 100) {
    percent = 100;
  }
  snprintf(s_download_progress_text, sizeof(s_download_progress_text), "Downloading %u%%", percent);
  status_set_message(s_download_progress_text);
}

static uint8_t prv_calculate_frame_sequence_percent(uint32_t active_frame_index) {
  if (s_frame_count == 0) {
    return 0;
  }

  uint32_t scaled_total = (uint32_t)s_frame_count * 1000u;
  uint32_t scaled_done = (uint32_t)s_frame_complete_count * 1000u;

  if (active_frame_index < s_frame_count &&
      s_frame_size[active_frame_index] > 0 &&
      !s_frame_complete[active_frame_index]) {
    uint32_t partial = (uint32_t)((s_frame_received[active_frame_index] * 1000u) / s_frame_size[active_frame_index]);
    if (partial > 1000u) {
      partial = 1000u;
    }
    scaled_done += partial;
  }

  uint32_t percent = (scaled_done * 100u) / scaled_total;
  if (percent > 100u) {
    percent = 100u;
  }
  return (uint8_t)percent;
}

static uint8_t prv_get_current_download_percent(void) {
  if (s_frame_count > 0) {
    uint32_t scaled_total = (uint32_t)s_frame_count * 1000u;
    uint32_t scaled_done = (uint32_t)s_frame_complete_count * 1000u;
    uint32_t best_partial = 0;

    for (uint16_t i = 0; i < s_frame_count; i++) {
      if (s_frame_complete[i] || s_frame_size[i] == 0) {
        continue;
      }
      uint32_t partial = (uint32_t)((s_frame_received[i] * 1000u) / s_frame_size[i]);
      if (partial > 1000u) {
        partial = 1000u;
      }
      if (partial > best_partial) {
        best_partial = partial;
      }
    }

    scaled_done += best_partial;
    uint32_t percent = (scaled_done * 100u) / scaled_total;
    if (percent > 100u) {
      percent = 100u;
    }
    return (uint8_t)percent;
  }

  if (s_image_size > 0) {
    uint32_t percent = (uint32_t)((s_image_received * 100u) / s_image_size);
    if (percent > 100u) {
      percent = 100u;
    }
    return (uint8_t)percent;
  }

  return 0;
}

static void prv_notify_selection(void) {
  if (s_selection_handler) {
    s_selection_handler(&s_pokemon);
  }
}

static void prv_delete_persisted_image(void) {
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_IMAGE)) {
    return;
  }

  ImageStoreHeader header = {0};
  int read_size = persist_read_data(PERSIST_KEY_DOWNLOADED_IMAGE, &header, sizeof(header));
  if (read_size == sizeof(header) && header.magic == IMAGE_STORE_MAGIC && header.version <= STORAGE_FORMAT_VERSION) {
    uint32_t block_count = (header.size + STORAGE_BLOCK_SIZE - 1) / STORAGE_BLOCK_SIZE;
    if (block_count <= MAX_STORAGE_BLOCKS) {
      for (uint32_t i = 0; i < block_count; i++) {
        uint32_t key = prv_image_data_key(i);
        if (persist_exists(key)) {
          persist_delete(key);
        }
      }
    }
  }
  persist_delete(PERSIST_KEY_DOWNLOADED_IMAGE);
}

static void prv_delete_persisted_frame_sequence(void) {
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE)) {
    return;
  }

  FrameStoreHeader header = {0};
  int read_size = persist_read_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, &header, sizeof(header));
  if (read_size == sizeof(header) && header.magic == FRAME_STORE_MAGIC && header.version <= STORAGE_FORMAT_VERSION) {
    for (uint16_t frame_index = 0; frame_index < header.frame_count; frame_index++) {
      FrameStoreInfo info = {0};
      uint32_t meta_key = prv_frame_meta_key(frame_index);
      int meta_size = persist_read_data(meta_key, &info, sizeof(info));
      if (meta_size == sizeof(info) && info.size > 0) {
        uint32_t block_count = (info.size + STORAGE_BLOCK_SIZE - 1) / STORAGE_BLOCK_SIZE;
        if (block_count <= MAX_STORAGE_BLOCKS) {
          for (uint32_t block_index = 0; block_index < block_count; block_index++) {
            uint32_t data_key = prv_frame_data_key(frame_index, block_index);
            if (persist_exists(data_key)) {
              persist_delete(data_key);
            }
          }
        }
      }
      if (persist_exists(meta_key)) {
        persist_delete(meta_key);
      }
    }
  }
  persist_delete(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE);
}

static bool prv_allocate_frame_sequence(uint32_t frame_count);
static bool prv_load_persisted_frame_sequence(void);
static bool prv_begin_frame_storage(uint16_t frame_count, uint8_t selected_index);
static bool prv_persist_frame(uint16_t frame_index);
static bool prv_finish_frame_storage(void);
static bool prv_persist_image(const uint8_t *data, size_t size, uint8_t selected_index);
static bool prv_persisted_image_available(uint8_t selected_index);
static void prv_save_selection(void);

static void prv_reset_image_buffer(void) {
  if (s_image_buffer) {
    free(s_image_buffer);
    s_image_buffer = NULL;
  }
  s_image_size = 0;
  s_image_received = 0;
  s_image_chunk_total = 0;
}

static void prv_reset_frame_sequence(void) {
  if (s_frame_data) {
    for (uint16_t i = 0; i < s_frame_count; i++) {
      free(s_frame_data[i]);
    }
    free(s_frame_data);
    s_frame_data = NULL;
  }
  if (s_frame_size) {
    free(s_frame_size);
    s_frame_size = NULL;
  }
  if (s_frame_received) {
    free(s_frame_received);
    s_frame_received = NULL;
  }
  if (s_frame_delay) {
    free(s_frame_delay);
    s_frame_delay = NULL;
  }
  if (s_frame_complete) {
    free(s_frame_complete);
    s_frame_complete = NULL;
  }
  s_frame_count = 0;
  s_frame_complete_count = 0;
  s_frame_sequence_ready = false;
  s_frame_pokemon_index = UINT8_MAX;
}

static bool prv_begin_frame_storage(uint16_t frame_count, uint8_t selected_index) {
  if (frame_count == 0) {
    return false;
  }

  prv_delete_persisted_frame_sequence();
  FrameStoreHeader header = {
    .magic = FRAME_STORE_MAGIC,
    .frame_count = frame_count,
    .selected_index = selected_index,
    .version = STORAGE_FORMAT_VERSION,
    .state = STORAGE_STATE_STAGING,
  };
  return persist_write_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, &header, sizeof(header)) == sizeof(header);
}

static bool prv_persist_frame(uint16_t frame_index) {
  if (frame_index >= s_frame_count || !s_frame_data[frame_index] || s_frame_size[frame_index] == 0 ||
      s_frame_size[frame_index] > (size_t)STORAGE_BLOCK_SIZE * MAX_STORAGE_BLOCKS) {
    return false;
  }

  FrameStoreInfo info = {
    .size = (uint32_t)s_frame_size[frame_index],
    .delay = s_frame_delay[frame_index],
  };
  uint32_t meta_key = prv_frame_meta_key(frame_index);
  if (persist_write_data(meta_key, &info, sizeof(info)) != sizeof(info)) {
    return false;
  }

  for (size_t offset = 0, block_index = 0; offset < s_frame_size[frame_index]; block_index++) {
    size_t block_size = s_frame_size[frame_index] - offset;
    if (block_size > STORAGE_BLOCK_SIZE) {
      block_size = STORAGE_BLOCK_SIZE;
    }
    uint32_t data_key = prv_frame_data_key(frame_index, (uint32_t)block_index);
    if (persist_write_data(data_key, s_frame_data[frame_index] + offset, block_size) != (int)block_size) {
      return false;
    }
    offset += block_size;
  }

  return true;
}

static bool prv_finish_frame_storage(void) {
  if (s_frame_complete_count != s_frame_count) {
    return false;
  }
  FrameStoreHeader header = {0};
  if (persist_read_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, &header, sizeof(header)) != sizeof(header) ||
      header.magic != FRAME_STORE_MAGIC || header.version != STORAGE_FORMAT_VERSION ||
      header.state != STORAGE_STATE_STAGING || header.frame_count != s_frame_count ||
      header.selected_index != s_frame_pokemon_index) {
    return false;
  }

  header.state = STORAGE_STATE_READY;
  return persist_write_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, &header, sizeof(header)) == sizeof(header);
}

static bool prv_load_persisted_frame_sequence(void) {
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE)) {
    return false;
  }

  FrameStoreHeader header = {0};
  int header_size = persist_read_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, &header, sizeof(header));
  if (header_size != sizeof(header) || header.magic != FRAME_STORE_MAGIC) {
    persist_delete(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE);
    return false;
  }
  if (header.version != STORAGE_FORMAT_VERSION) {
    persist_delete(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE);
    return false;
  }
  if (header.state != STORAGE_STATE_READY || header.frame_count == 0) {
    prv_delete_persisted_frame_sequence();
    return false;
  }

  prv_reset_frame_sequence();
  if (!prv_allocate_frame_sequence(header.frame_count)) {
    return false;
  }

  size_t total_size = sizeof(header);
  for (uint16_t frame_index = 0; frame_index < header.frame_count; frame_index++) {
    FrameStoreInfo info = {0};
    uint32_t meta_key = prv_frame_meta_key(frame_index);
    int meta_size = persist_read_data(meta_key, &info, sizeof(info));
    if (meta_size != sizeof(info) || info.size == 0 || info.size > (uint32_t)STORAGE_BLOCK_SIZE * MAX_STORAGE_BLOCKS) {
      goto load_failed;
    }

    s_frame_size[frame_index] = info.size;
    s_frame_delay[frame_index] = info.delay;
    s_frame_received[frame_index] = info.size;
    s_frame_complete[frame_index] = true;
    s_frame_complete_count++;
    total_size += sizeof(info) + info.size;

    uint32_t block_count = (info.size + STORAGE_BLOCK_SIZE - 1) / STORAGE_BLOCK_SIZE;
    for (uint32_t block_index = 0; block_index < block_count; block_index++) {
      size_t expected_size = info.size - (size_t)block_index * STORAGE_BLOCK_SIZE;
      if (expected_size > STORAGE_BLOCK_SIZE) {
        expected_size = STORAGE_BLOCK_SIZE;
      }
      if (persist_get_size(prv_frame_data_key(frame_index, block_index)) != (int)expected_size) {
        goto load_failed;
      }
    }
  }

  if (total_size > persist_get_max_size()) {
    goto load_failed;
  }

  s_frame_pokemon_index = header.selected_index;
  s_frame_sequence_ready = true;
  if (header.selected_index < s_pokemon_count) {
    s_pokemon = s_pokemon_options[header.selected_index];
  } else {
    s_pokemon = s_default_dynamic_pokemon;
  }
  s_pokemon.selected_index = header.selected_index;
  prv_save_selection();
  return true;

load_failed:
  prv_reset_frame_sequence();
  prv_delete_persisted_frame_sequence();
  return false;
}

static bool prv_persist_image(const uint8_t *data, size_t size, uint8_t selected_index) {
  if (!data || size == 0 || size > (size_t)STORAGE_BLOCK_SIZE * MAX_STORAGE_BLOCKS ||
      size + sizeof(ImageStoreHeader) > persist_get_max_size()) {
    return false;
  }

  prv_delete_persisted_image();
  ImageStoreHeader header = {
    .magic = IMAGE_STORE_MAGIC,
    .size = (uint32_t)size,
    .selected_index = selected_index,
    .version = STORAGE_FORMAT_VERSION,
    .state = STORAGE_STATE_STAGING,
  };
  if (persist_write_data(PERSIST_KEY_DOWNLOADED_IMAGE, &header, sizeof(header)) != sizeof(header)) {
    return false;
  }

  for (size_t offset = 0, block_index = 0; offset < size; block_index++) {
    size_t block_size = size - offset;
    if (block_size > STORAGE_BLOCK_SIZE) {
      block_size = STORAGE_BLOCK_SIZE;
    }
    if (persist_write_data(prv_image_data_key((uint32_t)block_index), data + offset, block_size) != (int)block_size) {
      prv_delete_persisted_image();
      return false;
    }
    offset += block_size;
  }

  header.state = STORAGE_STATE_READY;
  if (persist_write_data(PERSIST_KEY_DOWNLOADED_IMAGE, &header, sizeof(header)) != sizeof(header)) {
    prv_delete_persisted_image();
    return false;
  }
  return true;
}

static bool prv_persisted_image_available(uint8_t selected_index) {
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_IMAGE)) {
    return false;
  }

  ImageStoreHeader header = {0};
  int header_size = persist_read_data(PERSIST_KEY_DOWNLOADED_IMAGE, &header, sizeof(header));
  if (header_size != sizeof(header) || header.magic != IMAGE_STORE_MAGIC ||
      header.version != STORAGE_FORMAT_VERSION || header.state != STORAGE_STATE_READY ||
      header.selected_index != selected_index || header.size == 0 ||
      header.size > (uint32_t)STORAGE_BLOCK_SIZE * MAX_STORAGE_BLOCKS) {
    return false;
  }

  uint32_t block_count = (header.size + STORAGE_BLOCK_SIZE - 1) / STORAGE_BLOCK_SIZE;
  for (uint32_t block_index = 0; block_index < block_count; block_index++) {
    size_t expected_size = header.size - (size_t)block_index * STORAGE_BLOCK_SIZE;
    if (expected_size > STORAGE_BLOCK_SIZE) {
      expected_size = STORAGE_BLOCK_SIZE;
    }
    if (persist_get_size(prv_image_data_key(block_index)) != (int)expected_size) {
      return false;
    }
  }
  return true;
}

static bool prv_allocate_frame_sequence(uint32_t frame_count) {
  if (frame_count == 0) {
    return false;
  }

  s_frame_data = calloc(frame_count, sizeof(uint8_t *));
  s_frame_size = calloc(frame_count, sizeof(size_t));
  s_frame_received = calloc(frame_count, sizeof(size_t));
  s_frame_delay = calloc(frame_count, sizeof(uint32_t));
  s_frame_complete = calloc(frame_count, sizeof(bool));

  if (!s_frame_data || !s_frame_size || !s_frame_received || !s_frame_delay || !s_frame_complete) {
    prv_reset_frame_sequence();
    return false;
  }

  s_frame_count = (uint16_t)frame_count;
  s_frame_complete_count = 0;
  s_frame_sequence_ready = false;
  return true;
}

static void prv_save_selection(void) {
  persist_write_int(PERSIST_KEY_SELECTED_POKEMON, s_pokemon.selected_index);
}

static void prv_load_selection(void) {
  if (persist_exists(PERSIST_KEY_SELECTED_POKEMON)) {
    int selected_index = persist_read_int(PERSIST_KEY_SELECTED_POKEMON);
    if (selected_index >= 0 && selected_index <= UINT8_MAX) {
      if (selected_index < (int)s_pokemon_count) {
        s_pokemon = s_pokemon_options[selected_index];
      } else {
        s_pokemon = s_default_dynamic_pokemon;
      }
      s_pokemon.selected_index = (uint8_t)selected_index;
    }
  }
}

static int prv_base64_value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static size_t prv_base64_decode(const char *src, uint8_t *dst, size_t dst_size) {
  size_t out = 0;
  int val = 0;
  int valb = -8;
  for (size_t i = 0; src[i]; i++) {
    char c = src[i];
    if (c == '=') break;
    int d = prv_base64_value(c);
    if (d < 0) continue;
    val = (val << 6) | d;
    valb += 6;
    if (valb >= 0) {
      if (out >= dst_size) {
        return 0;
      }
      dst[out++] = (uint8_t)((val >> valb) & 0xFF);
      valb -= 8;
    }
  }
  return out;
}

static void prv_send_status_message(const char *status, const char *pokemon_name) {
  DictionaryIterator *out_iter;
  AppMessageResult result = app_message_outbox_begin(&out_iter);
  if (result != APP_MSG_OK || !out_iter) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to open outbox: %d", (int)result);
    return;
  }

  dict_write_cstring(out_iter, MESSAGE_KEY_download_status, status);
  if (pokemon_name) {
    dict_write_cstring(out_iter, MESSAGE_KEY_pokemon_name, pokemon_name);
  }

  result = app_message_outbox_send();
  if (result != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to send download status: %d", (int)result);
  }
}

static const char *prv_get_pokemon_name(uint8_t selected_index) {
  if (selected_index >= s_pokemon_count) {
    return "Unknown";
  }
  return s_pokemon_names[selected_index];
}

static void prv_apply_selection_internal(uint8_t selected_index, bool clear_cached_data) {
  bool selection_changed = s_pokemon.selected_index != selected_index;
  if (selection_changed && clear_cached_data) {
    prv_reset_image_buffer();
    prv_delete_persisted_image();
    prv_delete_persisted_frame_sequence();
    prv_reset_frame_sequence();
  }

  if (selected_index < s_pokemon_count) {
    s_pokemon = s_pokemon_options[selected_index];
    s_pokemon.selected_index = selected_index;
  } else {
    // Dynamic IDs are downloaded-only entries sourced from manifest.
    s_pokemon = s_default_dynamic_pokemon;
    s_pokemon.selected_index = selected_index;
  }

  prv_save_selection();
  prv_notify_selection();
  if (selected_index < s_pokemon_count) {
    status_set_message(prv_get_pokemon_name(selected_index));
    prv_send_status_message("selected", prv_get_pokemon_name(selected_index));
  } else {
    status_set_message("Selected");
    prv_send_status_message("selected", NULL);
  }
}

static void prv_apply_selection(uint8_t selected_index) {
  prv_apply_selection_internal(selected_index, true);
}

static void prv_set_pending_selection(uint8_t selected_index) {
  s_pending_selected_index = selected_index;
  s_image_pokemon_index = selected_index;
}

static void prv_clear_pending_selection(void) {
  s_pending_selected_index = UINT8_MAX;
  s_image_pokemon_index = UINT8_MAX;
}

static void prv_fail_download(const char *message, bool reset_buffers) {
  if (message) {
    status_set_message(message);
  }
  prv_send_status_message("download_failed", NULL);
  prv_clear_pending_selection();
  prv_delete_persisted_frame_sequence();
  prv_delete_persisted_image();
  if (reset_buffers) {
    prv_reset_image_buffer();
    prv_reset_frame_sequence();
  }
}

static void prv_inbox_received_callback(DictionaryIterator *iter, void *context) {
  Tuple *pokemon_id_tuple = dict_find(iter, MESSAGE_KEY_pokemon_id);
  Tuple *download_status_tuple = dict_find(iter, MESSAGE_KEY_download_status);
  Tuple *pokemon_name_tuple = dict_find(iter, MESSAGE_KEY_pokemon_name);

  if (pokemon_id_tuple) {
    uint8_t selected_index = pokemon_id_tuple->value->uint8;
    APP_LOG(APP_LOG_LEVEL_INFO, "Received pokemon_id=%d", selected_index);
    prv_delete_persisted_frame_sequence();
    prv_delete_persisted_image();
    prv_reset_image_buffer();
    prv_reset_frame_sequence();
    prv_set_pending_selection(selected_index);
    prv_set_download_percent(0);
    return;
  }

  Tuple *frame_count_tuple = dict_find(iter, MESSAGE_KEY_frame_count);
  if (frame_count_tuple) {
    uint32_t frame_count = frame_count_tuple->value->uint32;
    APP_LOG(APP_LOG_LEVEL_INFO, "Received frame_count=%u", frame_count);
    prv_delete_persisted_frame_sequence();
    prv_reset_image_buffer();
    prv_reset_frame_sequence();
    if (!prv_allocate_frame_sequence(frame_count)) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate frame sequence %u", frame_count);
      prv_fail_download("No mem", true);
      return;
    }
    s_frame_pokemon_index = s_pending_selected_index == UINT8_MAX ? s_pokemon.selected_index : s_pending_selected_index;
    if (!prv_begin_frame_storage(s_frame_count, s_frame_pokemon_index)) {
      prv_fail_download("Storage full", true);
      return;
    }
    prv_set_download_percent(0);
    return;
  }

  Tuple *frame_index_tuple = dict_find(iter, MESSAGE_KEY_frame_index);
  Tuple *frame_delay_tuple = dict_find(iter, MESSAGE_KEY_frame_delay);
  Tuple *frame_data_tuple = dict_find(iter, MESSAGE_KEY_frame_data);
  Tuple *chunk_total_tuple = dict_find(iter, MESSAGE_KEY_chunk_total);
  Tuple *chunk_start_tuple = dict_find(iter, MESSAGE_KEY_chunk_start);
  Tuple *image_size_tuple = dict_find(iter, MESSAGE_KEY_image_size);
  if (frame_index_tuple && frame_delay_tuple && frame_data_tuple && chunk_total_tuple && chunk_start_tuple && image_size_tuple) {
    uint32_t frame_index = frame_index_tuple->value->uint32;
    uint32_t frame_delay = frame_delay_tuple->value->uint32;
    uint32_t chunk_total = chunk_total_tuple->value->uint32;
    uint32_t chunk_start = chunk_start_tuple->value->uint32;
    uint32_t image_size = image_size_tuple->value->uint32;

    if (s_frame_count == 0 || frame_index >= s_frame_count) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Invalid frame index %u", frame_index);
      return;
    }

    if (!s_frame_data[frame_index] || s_frame_size[frame_index] != image_size) {
      if (s_frame_data[frame_index]) {
        free(s_frame_data[frame_index]);
      }
      s_frame_data[frame_index] = malloc(image_size);
      if (!s_frame_data[frame_index]) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate frame data %u", image_size);
        prv_fail_download("No mem", true);
        return;
      }
      s_frame_size[frame_index] = image_size;
      s_frame_received[frame_index] = 0;
      s_frame_delay[frame_index] = frame_delay;
      s_frame_complete[frame_index] = false;
      memset(s_frame_data[frame_index], 0, image_size);
    }

    if (chunk_start >= s_frame_size[frame_index]) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Invalid chunk_start %u for frame %u", chunk_start, frame_index);
      return;
    }

    size_t available = s_frame_size[frame_index] - chunk_start;
    size_t decoded = prv_base64_decode(frame_data_tuple->value->cstring, s_frame_data[frame_index] + chunk_start, available);
    if (decoded == 0) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to decode frame chunk %u", frame_index);
      prv_fail_download("Decode fail", true);
      return;
    }

    size_t frame_end = (size_t)chunk_start + decoded;
    if (frame_end > s_frame_received[frame_index]) {
      s_frame_received[frame_index] = frame_end;
    }
    s_frame_delay[frame_index] = frame_delay;
    APP_LOG(APP_LOG_LEVEL_INFO, "Received frame %u chunk start=%u size=%zu total=%u", frame_index, chunk_start, decoded, chunk_total);

    prv_set_download_percent(prv_calculate_frame_sequence_percent(frame_index));

    if (!s_frame_complete[frame_index] && s_frame_received[frame_index] >= s_frame_size[frame_index]) {
      s_frame_complete[frame_index] = true;
      s_frame_complete_count++;
      if (!prv_persist_frame((uint16_t)frame_index)) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to persist frame %u", frame_index);
        prv_fail_download("Storage full", true);
        return;
      }
      free(s_frame_data[frame_index]);
      s_frame_data[frame_index] = NULL;
    }

    if (s_frame_complete_count == s_frame_count) {
      if (!prv_finish_frame_storage()) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to commit frame sequence");
        prv_fail_download("Storage full", true);
        return;
      }
      s_frame_sequence_ready = true;
      status_set_message("Downloaded");
      if (s_pending_selected_index != UINT8_MAX) {
        prv_apply_selection_internal(s_pending_selected_index, false);
        prv_clear_pending_selection();
      }
    }
    return;
  }

  Tuple *chunk_total_tuple_old = dict_find(iter, MESSAGE_KEY_chunk_total);
  Tuple *chunk_start_tuple_old = dict_find(iter, MESSAGE_KEY_chunk_start);
  Tuple *image_chunk_tuple_old = dict_find(iter, MESSAGE_KEY_image_chunk);
  if (chunk_total_tuple_old && chunk_start_tuple_old && image_chunk_tuple_old && image_size_tuple) {
    uint32_t chunk_total = chunk_total_tuple_old->value->uint32;
    uint32_t chunk_start = chunk_start_tuple_old->value->uint32;
    uint32_t image_size = image_size_tuple->value->uint32;

    if (!s_image_buffer || s_image_size != image_size) {
      prv_reset_image_buffer();
      s_image_buffer = malloc(image_size);
      if (!s_image_buffer) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate image buffer %u", image_size);
        prv_fail_download("No mem", true);
        return;
      }
      s_image_size = image_size;
      s_image_chunk_total = chunk_total;
      s_image_received = 0;
    }

    if (chunk_start >= s_image_size) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Invalid chunk_start %u", chunk_start);
      return;
    }

    size_t available = s_image_size - chunk_start;
    size_t decoded = prv_base64_decode(image_chunk_tuple_old->value->cstring, s_image_buffer + chunk_start, available);
    if (decoded == 0) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to decode chunk %u", chunk_start);
      prv_fail_download("Decode fail", true);
      return;
    }

    size_t image_end = (size_t)chunk_start + decoded;
    if (image_end > s_image_received) {
      s_image_received = image_end;
    }
    APP_LOG(APP_LOG_LEVEL_INFO, "Received chunk %u size=%zu total=%u", chunk_start, decoded, chunk_total);

    if (s_image_size > 0) {
      uint8_t percent = (uint8_t)((s_image_received * 100u) / s_image_size);
      prv_set_download_percent(percent);
    }

    if (s_image_received >= s_image_size) {
      uint8_t downloaded_index = s_image_pokemon_index == UINT8_MAX ? s_pokemon.selected_index : s_image_pokemon_index;
      if (!prv_persist_image(s_image_buffer, s_image_size, downloaded_index)) {
        prv_fail_download("Storage full", true);
        return;
      }
      status_set_message("Image saved");
      if (s_pending_selected_index != UINT8_MAX && downloaded_index == s_pending_selected_index) {
        uint8_t pending_index = s_pending_selected_index;
        prv_reset_image_buffer();
        prv_apply_selection_internal(pending_index, false);
        prv_clear_pending_selection();
      }
    }
    return;
  }

  if (download_status_tuple) {
    const char *status = download_status_tuple->value->cstring;
    const char *pokemon_name = pokemon_name_tuple ? pokemon_name_tuple->value->cstring : NULL;
    APP_LOG(APP_LOG_LEVEL_INFO, "Received download_status=%s pokemon_name=%s", status, pokemon_name ? pokemon_name : "(nil)");
    if (status) {
      if (strcmp(status, "downloading") == 0) {
        prv_set_download_percent(prv_get_current_download_percent());
      } else if (strcmp(status, "companion_ready") == 0) {
        if (s_has_cached_download) {
          status_set_message("Using cache");
        } else {
          prv_send_status_message("request_list", NULL);
        }
      } else if (strcmp(status, "fetching") == 0) {
        status_set_message("Fetching file");
      } else if (strcmp(status, "fetched") == 0) {
        status_set_message("File received");
      } else if (strcmp(status, "sending_frames") == 0) {
        status_set_message("Sending frames");
      } else if (strcmp(status, "sending_raw") == 0) {
        status_set_message("Sending image");
      } else if (strcmp(status, "cache_used") == 0) {
        status_set_message("Using cache");
      } else if (strcmp(status, "downloaded") == 0) {
        if (s_pending_selected_index != UINT8_MAX) {
          uint8_t pending_index = s_pending_selected_index;
          bool has_ready_frames = s_frame_sequence_ready && s_frame_pokemon_index == pending_index;
          bool has_ready_raw_image = s_image_buffer && s_image_size > 0 && s_image_received >= s_image_size && s_image_pokemon_index == pending_index;

          // Ensure newly downloaded assets are applied immediately, even if completion
          // was observed through status before chunk-complete logic ran locally.
          if (has_ready_frames || has_ready_raw_image) {
            APP_LOG(APP_LOG_LEVEL_INFO, "Applying pending selection %u on downloaded status", pending_index);
            prv_apply_selection_internal(pending_index, false);
            prv_clear_pending_selection();
          } else {
            APP_LOG(APP_LOG_LEVEL_INFO, "Downloaded status arrived before payload ready for %u", pending_index);
          }
        }

        if (pokemon_name) {
          status_set_message(pokemon_name);
        } else {
          status_set_message("Downloaded");
        }
      } else if (strcmp(status, "download_failed") == 0) {
        prv_clear_pending_selection();
        if (pokemon_name) {
          static char error_text[32];
          snprintf(error_text, sizeof(error_text), "%s failed", pokemon_name);
          status_set_message(error_text);
        } else {
          status_set_message("Download failed");
        }
      } else if (strcmp(status, "manifest_loaded") == 0) {
        // Skip "Catalog updated" message if a download is currently in progress
        bool download_in_progress = 
          (s_pending_selected_index != UINT8_MAX) ||
          (s_image_size > 0 && s_image_received < s_image_size) ||
          (s_frame_count > 0 && s_frame_complete_count < s_frame_count);
        
        if (!download_in_progress) {
          status_set_message("Catalog updated");
        }
      } else if (strcmp(status, "manifest_fallback") == 0) {
        status_set_message("Catalog offline");
      }
    }
    return;
  }

  if (pokemon_name_tuple) {
    APP_LOG(APP_LOG_LEVEL_INFO, "Received pokemon_name=%s", pokemon_name_tuple->value->cstring);
  }
}

static void prv_inbox_dropped_callback(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage inbox dropped: %d", (int)reason);
  static char error_text[24];
  snprintf(error_text, sizeof(error_text), "Inbox dropped %d", (int)reason);
  status_set_message(error_text);
}

static void prv_outbox_failed_callback(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage outbox failed: %d", (int)reason);
  static char error_text[24];
  snprintf(error_text, sizeof(error_text), "Outbox failed %d", (int)reason);
  status_set_message(error_text);
}

static void prv_outbox_sent_callback(DictionaryIterator *iter, void *context) {
  APP_LOG(APP_LOG_LEVEL_INFO, "AppMessage sent successfully");
}

void config_init(void) {
  prv_load_selection();
  bool has_cached_frames = prv_load_persisted_frame_sequence();
  bool has_cached_image = !has_cached_frames && prv_persisted_image_available(s_pokemon.selected_index);
  s_has_cached_download = has_cached_frames || has_cached_image;
  app_message_register_inbox_received(prv_inbox_received_callback);
  app_message_register_inbox_dropped(prv_inbox_dropped_callback);
  app_message_register_outbox_failed(prv_outbox_failed_callback);
  app_message_register_outbox_sent(prv_outbox_sent_callback);
  app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum());
  prv_notify_selection();
}

void config_deinit(void) {
  app_message_deregister_callbacks();
  s_selection_handler = NULL;
}

const PokemonConfig *config_get_pokemon(void) {
  return &s_pokemon;
}

uint8_t *config_get_downloaded_image(size_t *out_size) {
  if (out_size) {
    *out_size = 0;
  }
  if (!prv_persisted_image_available(s_pokemon.selected_index)) {
    return NULL;
  }

  ImageStoreHeader header = {0};
  if (persist_read_data(PERSIST_KEY_DOWNLOADED_IMAGE, &header, sizeof(header)) != sizeof(header)) {
    return NULL;
  }
  size_t size = header.size;

  uint8_t *data = malloc(size);
  if (!data) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate memory for persisted image");
    return NULL;
  }

  for (size_t offset = 0, block_index = 0; offset < size; block_index++) {
    size_t block_size = size - offset;
    if (block_size > STORAGE_BLOCK_SIZE) {
      block_size = STORAGE_BLOCK_SIZE;
    }
    if (persist_read_data(prv_image_data_key((uint32_t)block_index), data + offset, block_size) != (int)block_size) {
      free(data);
      return NULL;
    }
    offset += block_size;
  }
  if (out_size) {
    *out_size = size;
  }
  return data;
}

bool config_get_downloaded_image_view(const uint8_t **out_data, size_t *out_size, uint8_t selected_index) {
  if (out_data) {
    *out_data = NULL;
  }
  if (out_size) {
    *out_size = 0;
  }

  if (!s_image_buffer || s_image_size == 0 || s_image_received < s_image_size) {
    return false;
  }
  if (s_image_pokemon_index != selected_index) {
    return false;
  }

  if (out_data) {
    *out_data = s_image_buffer;
  }
  if (out_size) {
    *out_size = s_image_size;
  }
  return true;
}

bool config_get_downloaded_frame_data(uint16_t frame_index, uint8_t **out_data, size_t *out_size, uint8_t selected_index) {
  if (out_data) {
    *out_data = NULL;
  }
  if (out_size) {
    *out_size = 0;
  }

  if (!s_frame_sequence_ready || s_frame_pokemon_index != selected_index || frame_index >= s_frame_count) {
    return false;
  }

  size_t frame_size = s_frame_size[frame_index];
  if (frame_size == 0) {
    return false;
  }

  if (!s_frame_data[frame_index]) {
    uint8_t *frame_data = malloc(frame_size);
    if (!frame_data) {
      return false;
    }

    for (size_t offset = 0, block_index = 0; offset < frame_size; block_index++) {
      size_t block_size = frame_size - offset;
      if (block_size > STORAGE_BLOCK_SIZE) {
        block_size = STORAGE_BLOCK_SIZE;
      }
      if (persist_read_data(prv_frame_data_key(frame_index, (uint32_t)block_index), frame_data + offset, block_size) != (int)block_size) {
        free(frame_data);
        return false;
      }
      offset += block_size;
    }
    s_frame_data[frame_index] = frame_data;
  }

  if (out_data) {
    *out_data = s_frame_data[frame_index];
  }
  if (out_size) {
    *out_size = frame_size;
  }
  return true;
}

void config_release_downloaded_frame_data(uint16_t frame_index, uint8_t selected_index) {
  if (!s_frame_sequence_ready || s_frame_pokemon_index != selected_index || frame_index >= s_frame_count) {
    return;
  }

  if (frame_index == 0) {
    return;
  }

  if (s_frame_data && s_frame_data[frame_index]) {
    free(s_frame_data[frame_index]);
    s_frame_data[frame_index] = NULL;
  }
}

void config_set_pokemon(uint32_t resource_id, int16_t x_offset, int16_t y_offset) {
  s_pokemon.resource_id = resource_id;
  s_pokemon.x_offset = x_offset;
  s_pokemon.y_offset = y_offset;
  prv_notify_selection();
}

bool config_get_downloaded_frame_sequence(
    uint16_t *out_frame_count,
  const size_t **out_frame_sizes,
  const uint32_t **out_frame_delays,
  uint8_t selected_index) {
  if (!s_frame_sequence_ready || s_frame_pokemon_index != selected_index) {
    return false;
  }

  if (out_frame_count) {
    *out_frame_count = s_frame_count;
  }
  if (out_frame_sizes) {
    *out_frame_sizes = s_frame_size;
  }
  if (out_frame_delays) {
    *out_frame_delays = s_frame_delay;
  }
  return true;
}

void config_set_selected_handler(PokemonSelectedHandler handler) {
  s_selection_handler = handler;
}

void config_select_pokemon_by_index(uint8_t selected_index) {
  prv_apply_selection(selected_index);
}
