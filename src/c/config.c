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

static const size_t s_pokemon_count = sizeof(s_pokemon_options) / sizeof(s_pokemon_options[0]);
static PokemonSelectedHandler s_selection_handler = NULL;
static uint8_t s_frame_pokemon_index = UINT8_MAX;
static uint8_t s_pending_selected_index = UINT8_MAX;
static uint8_t s_image_pokemon_index = UINT8_MAX;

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
  if (persist_exists(PERSIST_KEY_DOWNLOADED_IMAGE)) {
    persist_delete(PERSIST_KEY_DOWNLOADED_IMAGE);
  }
}

static void prv_delete_persisted_frame_sequence(void) {
  if (persist_exists(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE)) {
    persist_delete(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE);
  }
}

static void prv_write_u16(uint8_t *dst, uint16_t value) {
  dst[0] = value & 0xFF;
  dst[1] = (value >> 8) & 0xFF;
}

static void prv_write_u32(uint8_t *dst, uint32_t value) {
  dst[0] = value & 0xFF;
  dst[1] = (value >> 8) & 0xFF;
  dst[2] = (value >> 16) & 0xFF;
  dst[3] = (value >> 24) & 0xFF;
}

static uint16_t prv_read_u16(const uint8_t *src) {
  return (uint16_t)(src[0] | (src[1] << 8));
}

static uint32_t prv_read_u32(const uint8_t *src) {
  return (uint32_t)(src[0] | (src[1] << 8) | (src[2] << 16) | (src[3] << 24));
}

static bool prv_load_persisted_frame_sequence(void);
static bool prv_save_persisted_frame_sequence(void);
static bool prv_allocate_frame_sequence(uint32_t frame_count);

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

static bool prv_save_persisted_frame_sequence(void) {
  if (!s_frame_sequence_ready || s_frame_count == 0 || s_frame_pokemon_index == UINT8_MAX) {
    return false;
  }

  size_t total_size = 1 + 1 + 2;
  for (uint16_t i = 0; i < s_frame_count; i++) {
    total_size += 4 + 4 + s_frame_size[i];
  }

  uint8_t *buffer = malloc(total_size);
  if (!buffer) {
    return false;
  }

  uint8_t *ptr = buffer;
  *ptr++ = 1;
  *ptr++ = s_frame_pokemon_index;
  prv_write_u16(ptr, s_frame_count);
  ptr += 2;

  for (uint16_t i = 0; i < s_frame_count; i++) {
    prv_write_u32(ptr, s_frame_delay[i]);
    ptr += 4;
    prv_write_u32(ptr, (uint32_t)s_frame_size[i]);
    ptr += 4;
    memcpy(ptr, s_frame_data[i], s_frame_size[i]);
    ptr += s_frame_size[i];
  }

  int32_t written = persist_write_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, buffer, total_size);
  bool saved = written == (int32_t)total_size;
  free(buffer);
  return saved;
}

static bool prv_load_persisted_frame_sequence(void) {
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE)) {
    return false;
  }

  size_t size = persist_get_size(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE);
  if (size < 4) {
    return false;
  }

  uint8_t *buffer = malloc(size);
  if (!buffer) {
    return false;
  }

  persist_read_data(PERSIST_KEY_DOWNLOADED_FRAME_SEQUENCE, buffer, size);
  uint8_t *ptr = buffer;
  size_t remaining = size;

  uint8_t version = *ptr++;
  uint8_t pokemon_index = *ptr++;
  ptr += 2;
  remaining -= 4;

  if (version != 1) {
    free(buffer);
    return false;
  }

  uint16_t frame_count = prv_read_u16(buffer + 2);
  if (frame_count == 0) {
    free(buffer);
    return false;
  }

  prv_reset_frame_sequence();
  if (!prv_allocate_frame_sequence(frame_count)) {
    free(buffer);
    return false;
  }

  s_frame_pokemon_index = pokemon_index;
  s_frame_sequence_ready = true;
  s_frame_complete_count = frame_count;

  ptr = buffer + 4;

  for (uint16_t i = 0; i < frame_count; i++) {
    if (remaining < 8) {
      prv_reset_frame_sequence();
      free(buffer);
      return false;
    }
    s_frame_delay[i] = prv_read_u32(ptr);
    ptr += 4;
    s_frame_size[i] = prv_read_u32(ptr);
    ptr += 4;
    remaining -= 8;

    if (remaining < s_frame_size[i]) {
      prv_reset_frame_sequence();
      free(buffer);
      return false;
    }

    s_frame_data[i] = malloc(s_frame_size[i]);
    if (!s_frame_data[i]) {
      prv_reset_frame_sequence();
      free(buffer);
      return false;
    }
    memcpy(s_frame_data[i], ptr, s_frame_size[i]);
    ptr += s_frame_size[i];
    remaining -= s_frame_size[i];
    s_frame_received[i] = s_frame_size[i];
    s_frame_complete[i] = true;
  }

  free(buffer);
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
    prv_reset_frame_sequence();
    prv_delete_persisted_frame_sequence();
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

static void prv_inbox_received_callback(DictionaryIterator *iter, void *context) {
  Tuple *pokemon_id_tuple = dict_find(iter, MESSAGE_KEY_pokemon_id);
  Tuple *download_status_tuple = dict_find(iter, MESSAGE_KEY_download_status);
  Tuple *pokemon_name_tuple = dict_find(iter, MESSAGE_KEY_pokemon_name);

  if (pokemon_id_tuple) {
    uint8_t selected_index = pokemon_id_tuple->value->uint8;
    APP_LOG(APP_LOG_LEVEL_INFO, "Received pokemon_id=%d", selected_index);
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
    prv_reset_image_buffer();
    prv_reset_frame_sequence();
    if (!prv_allocate_frame_sequence(frame_count)) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate frame sequence %u", frame_count);
      status_set_message("No mem");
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
        status_set_message("No mem");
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
      status_set_message("Decode fail");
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
    }

    if (s_frame_complete_count == s_frame_count) {
      s_frame_sequence_ready = true;
      s_frame_pokemon_index = (s_pending_selected_index == UINT8_MAX) ? s_pokemon.selected_index : s_pending_selected_index;
      if (!prv_save_persisted_frame_sequence()) {
        APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to save frame sequence persistently");
      }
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
        status_set_message("No mem");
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
      status_set_message("Decode fail");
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
      status_set_message("Image saved");
      if (s_image_size <= 20000) {
        persist_write_data(PERSIST_KEY_DOWNLOADED_IMAGE, s_image_buffer, s_image_size);
      }
      if (s_pending_selected_index != UINT8_MAX && s_image_pokemon_index == s_pending_selected_index) {
        prv_apply_selection_internal(s_pending_selected_index, false);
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
      } else if (strcmp(status, "fetching") == 0) {
        status_set_message("Fetching file");
      } else if (strcmp(status, "fetched") == 0) {
        status_set_message("File received");
      } else if (strcmp(status, "sending_frames") == 0) {
        status_set_message("Sending frames");
      } else if (strcmp(status, "sending_raw") == 0) {
        status_set_message("Sending image");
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
  app_message_register_inbox_received(prv_inbox_received_callback);
  app_message_register_inbox_dropped(prv_inbox_dropped_callback);
  app_message_register_outbox_failed(prv_outbox_failed_callback);
  app_message_register_outbox_sent(prv_outbox_sent_callback);
  app_message_open(app_message_inbox_size_maximum(), app_message_outbox_size_maximum());
  prv_notify_selection();
  prv_send_status_message("request_list", NULL);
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
  if (!persist_exists(PERSIST_KEY_DOWNLOADED_IMAGE)) {
    return NULL;
  }
  size_t size = persist_get_size(PERSIST_KEY_DOWNLOADED_IMAGE);
  if (size == 0) {
    return NULL;
  }

  uint8_t *data = malloc(size);
  if (!data) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate memory for persisted image");
    return NULL;
  }

  persist_read_data(PERSIST_KEY_DOWNLOADED_IMAGE, data, size);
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

void config_set_pokemon(uint32_t resource_id, int16_t x_offset, int16_t y_offset) {
  s_pokemon.resource_id = resource_id;
  s_pokemon.x_offset = x_offset;
  s_pokemon.y_offset = y_offset;
  prv_notify_selection();
}

bool config_get_downloaded_frame_sequence(
    uint16_t *out_frame_count,
    const uint8_t * const **out_frame_datas,
    const size_t **out_frame_sizes,
    const uint32_t **out_frame_delays,
    uint8_t selected_index) {
  if (!s_frame_sequence_ready) {
    prv_load_persisted_frame_sequence();
  }

  if (!s_frame_sequence_ready || s_frame_pokemon_index != selected_index) {
    return false;
  }

  if (out_frame_count) {
    *out_frame_count = s_frame_count;
  }
  if (out_frame_datas) {
    *out_frame_datas = (const uint8_t * const *)s_frame_data;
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
