#include "Animation.h"
#include <pebble.h>
#include "config.h"
#include "watchface.h"
#include <string.h>

static void prv_restore_png_palette_transparency(GBitmap *bitmap, const uint8_t *png_data, size_t png_data_size)
{
  static const uint8_t png_signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
  if (!bitmap || !png_data || png_data_size < sizeof(png_signature) || memcmp(png_data, png_signature, sizeof(png_signature)) != 0)
  {
    return;
  }

  GBitmapFormat format = gbitmap_get_format(bitmap);
  size_t palette_count = 0;
  switch (format)
  {
    case GBitmapFormat1BitPalette: palette_count = 2; break;
    case GBitmapFormat2BitPalette: palette_count = 4; break;
    case GBitmapFormat4BitPalette: palette_count = 16; break;
    default: return;
  }

  GColor *palette = gbitmap_get_palette(bitmap);
  if (!palette)
  {
    return;
  }

  for (size_t offset = sizeof(png_signature); png_data_size - offset >= 12; )
  {
    uint32_t chunk_size = ((uint32_t)png_data[offset] << 24) |
        ((uint32_t)png_data[offset + 1] << 16) |
        ((uint32_t)png_data[offset + 2] << 8) |
        png_data[offset + 3];
    if (chunk_size > png_data_size - offset - 12)
    {
      return;
    }

    const uint8_t *chunk_type = png_data + offset + 4;
    const uint8_t *chunk_data = png_data + offset + 8;
    if (memcmp(chunk_type, "tRNS", 4) == 0)
    {
      size_t transparency_count = chunk_size < palette_count ? chunk_size : palette_count;
      for (size_t i = 0; i < transparency_count; i++)
      {
        palette[i].argb = (palette[i].argb & 0x3Fu) | (chunk_data[i] == 255 ? 0xC0u : 0);
      }
      return;
    }

    if (memcmp(chunk_type, "IEND", 4) == 0)
    {
      return;
    }
    offset += (size_t)chunk_size + 12;
  }
}

static void prv_set_first_resource_frame(APNGAnimation *anim)
{
  if (!anim->sequence || !anim->bitmap || !anim->layer)
  {
    return;
  }

  uint32_t ignored = 0;
  gbitmap_sequence_restart(anim->sequence);
  if (gbitmap_sequence_update_bitmap_next_frame(anim->sequence, anim->bitmap, &ignored))
  {
    bitmap_layer_set_bitmap(anim->layer, anim->bitmap);
    layer_mark_dirty(bitmap_layer_get_layer(anim->layer));
  }
}

static uint16_t prv_count_resource_frames(uint32_t resource_id)
{
  GBitmapSequence *sequence = gbitmap_sequence_create_with_resource(resource_id);
  if (!sequence)
  {
    return 0;
  }

  GSize size = gbitmap_sequence_get_bitmap_size(sequence);
  GBitmap *bitmap = gbitmap_create_blank(size, GBitmapFormat8Bit);
  if (!bitmap)
  {
    gbitmap_sequence_destroy(sequence);
    return 0;
  }

  uint16_t count = 0;
  uint32_t delay = 0;
  gbitmap_sequence_restart(sequence);

  // Defensive guard against malformed resources.
  while (count < 512 && gbitmap_sequence_update_bitmap_next_frame(sequence, bitmap, &delay))
  {
    count++;
  }

  gbitmap_destroy(bitmap);
  gbitmap_sequence_destroy(sequence);
  return count;
}

static void prv_reset_to_first_downloaded_frame(APNGAnimation *anim)
{
  if (!anim->layer || !anim->frame_sizes || anim->frame_count == 0 || anim->downloaded_selected_index == UINT8_MAX)
  {
    return;
  }

  uint8_t *frame_data = NULL;
  size_t frame_size = 0;
  if (!config_get_downloaded_frame_data(0, &frame_data, &frame_size, anim->downloaded_selected_index))
  {
    return;
  }

  GBitmap *first_bitmap = gbitmap_create_from_png_data(frame_data, frame_size);
  prv_restore_png_palette_transparency(first_bitmap, frame_data, frame_size);
  if (!first_bitmap)
  {
    return;
  }

  if (anim->bitmap)
  {
    gbitmap_destroy(anim->bitmap);
  }

  anim->bitmap = first_bitmap;
  bitmap_layer_set_bitmap(anim->layer, anim->bitmap);
  layer_mark_dirty(bitmap_layer_get_layer(anim->layer));
}


static void apng_timer_handler(void *context)
{
  APNGAnimation *anim = (APNGAnimation *)context;

  if (!anim->animating || !anim->layer)
  {
    return;
  }

  if (anim->frame_count > 0 && anim->frame_sizes && anim->frame_delays && anim->downloaded_selected_index != UINT8_MAX)
  {
    uint16_t frame_index = anim->current_frame_index;
    if (frame_index >= anim->frame_count)
    {
      watchface_set_debug_frame_progress(anim->frame_count, anim->frame_count);
      prv_reset_to_first_downloaded_frame(anim);
      anim->animating = false;
      anim->timer = NULL;
      return;
    }

    uint8_t *frame_data = NULL;
    size_t frame_size = 0;
    if (!config_get_downloaded_frame_data(frame_index, &frame_data, &frame_size, anim->downloaded_selected_index))
    {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to load persisted frame %u", frame_index);
      watchface_set_debug_frame_progress(anim->current_frame_index, anim->frame_count);
      anim->animating = false;
      anim->timer = NULL;
      return;
    }

    GBitmap *next_bitmap = gbitmap_create_from_png_data(frame_data, frame_size);
    prv_restore_png_palette_transparency(next_bitmap, frame_data, frame_size);
    if (!next_bitmap)
    {
      config_release_downloaded_frame_data(frame_index, anim->downloaded_selected_index);
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create frame bitmap %u", frame_index);
      watchface_set_debug_frame_progress(anim->current_frame_index, anim->frame_count);
      anim->animating = false;
      anim->timer = NULL;
      return;
    }

    config_release_downloaded_frame_data(frame_index, anim->downloaded_selected_index);

    if (anim->bitmap)
    {
      gbitmap_destroy(anim->bitmap);
    }
    anim->bitmap = next_bitmap;
    bitmap_layer_set_bitmap(anim->layer, anim->bitmap);
    layer_mark_dirty(bitmap_layer_get_layer(anim->layer));

    uint32_t delay = anim->frame_delays[frame_index];
    if (delay == 0)
    {
      delay = 100;
    }

    anim->current_frame_index = frame_index + 1;
    watchface_set_debug_frame_progress(anim->current_frame_index, anim->frame_count);
    anim->timer = app_timer_register(delay, apng_timer_handler, anim);
    return;
  }

  if (!anim->sequence || !anim->bitmap)
  {
    anim->animating = false;
    anim->timer = NULL;
    return;
  }

  uint32_t next_delay;
  bool ok = gbitmap_sequence_update_bitmap_next_frame(
      anim->sequence,
      anim->bitmap,
      &next_delay);

  APP_LOG(APP_LOG_LEVEL_DEBUG,
          "sequence frame update ok=%d delay=%lu",
          ok,
          (unsigned long)next_delay);
  if (ok)
  {
    anim->current_frame_index++;
    watchface_set_debug_frame_progress(anim->current_frame_index, anim->resource_frame_count);
    layer_mark_dirty(bitmap_layer_get_layer(anim->layer));

    uint32_t delay = next_delay;
    if (delay == 0xFFFFFFFFu)
    {
      delay = 100; // 100 ms between frames
    }

    anim->timer = app_timer_register(
        delay,
        apng_timer_handler,
        anim);
  }
  else
  {
    watchface_set_debug_frame_progress(anim->resource_frame_count, anim->resource_frame_count);
    prv_set_first_resource_frame(anim);

    anim->animating = false;
    anim->timer = NULL;
  }
}

void apng_animation_load(APNGAnimation *anim, BitmapLayer *layer, uint32_t resource_id)
{
  APP_LOG(APP_LOG_LEVEL_DEBUG, "ENTERING apng_animation_load");
  if (anim->sequence)
  {
    gbitmap_sequence_destroy(anim->sequence);
    anim->sequence = NULL;
  }

  if (anim->bitmap)
  {
    gbitmap_destroy(anim->bitmap);
    anim->bitmap = NULL;
  }

  anim->layer = layer;
  anim->animating = false;
  anim->timer = NULL;
  anim->frame_sizes = NULL;
  anim->frame_delays = NULL;
  anim->frame_count = 0;
  anim->current_frame_index = 0;
  anim->resource_frame_count = 0;
  anim->downloaded_selected_index = UINT8_MAX;

  anim->resource_frame_count = prv_count_resource_frames(resource_id);

  anim->sequence =
      gbitmap_sequence_create_with_resource(resource_id);

  if (anim->sequence)
  {
    GSize bitmap_size = gbitmap_sequence_get_bitmap_size(anim->sequence);
    anim->bitmap = gbitmap_create_blank(bitmap_size, GBitmapFormat8Bit);

    // Decode only the first frame.
    uint32_t ignored;
    gbitmap_sequence_restart(anim->sequence);
    gbitmap_sequence_update_bitmap_next_frame(
        anim->sequence,
        anim->bitmap,
        &ignored);
  }
  else
  {
    anim->bitmap = NULL;
  }

  bitmap_layer_set_bitmap(layer, anim->bitmap);
  watchface_set_debug_frame_progress(0, anim->resource_frame_count);
}

bool apng_animation_load_png_data(APNGAnimation *anim, BitmapLayer *layer, const uint8_t *png_data, size_t png_data_size)
{
  APP_LOG(APP_LOG_LEVEL_DEBUG, "ENTERING apng_animation_load_png_data");

  if (anim->sequence)
  {
    gbitmap_sequence_destroy(anim->sequence);
    anim->sequence = NULL;
  }

  if (anim->bitmap)
  {
    gbitmap_destroy(anim->bitmap);
    anim->bitmap = NULL;
  }

  anim->layer = layer;
  anim->animating = false;
  anim->timer = NULL;
  anim->frame_sizes = NULL;
  anim->frame_delays = NULL;
  anim->frame_count = 0;
  anim->current_frame_index = 0;
  anim->resource_frame_count = 0;
  anim->downloaded_selected_index = UINT8_MAX;

  anim->bitmap = gbitmap_create_from_png_data(png_data, png_data_size);
  if (!anim->bitmap)
  {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create GBitmap from PNG data");
    return false;
  }

  prv_restore_png_palette_transparency(anim->bitmap, png_data, png_data_size);

  bitmap_layer_set_bitmap(layer, anim->bitmap);
  layer_mark_dirty(bitmap_layer_get_layer(layer));
  watchface_set_debug_frame_progress(0, 1);
  return true;
}

bool apng_animation_load_frame_sequence(
    APNGAnimation *anim,
    BitmapLayer *layer,
    const size_t *frame_sizes,
    const uint32_t *frame_delays,
  uint16_t frame_count,
  uint8_t selected_index)
{
  APP_LOG(APP_LOG_LEVEL_DEBUG, "ENTERING apng_animation_load_frame_sequence");

  if (anim->sequence)
  {
    gbitmap_sequence_destroy(anim->sequence);
    anim->sequence = NULL;
  }

  if (anim->bitmap)
  {
    gbitmap_destroy(anim->bitmap);
    anim->bitmap = NULL;
  }

  anim->layer = layer;
  anim->animating = false;
  anim->timer = NULL;
  anim->frame_sizes = frame_sizes;
  anim->frame_delays = frame_delays;
  anim->frame_count = frame_count;
  anim->current_frame_index = 0;
  anim->resource_frame_count = 0;
  anim->downloaded_selected_index = selected_index;

  if (frame_count == 0 || !frame_sizes || !frame_delays)
  {
    return false;
  }

  uint8_t *frame_data = NULL;
  size_t frame_size = 0;
  if (!config_get_downloaded_frame_data(0, &frame_data, &frame_size, anim->downloaded_selected_index))
  {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to load first persisted frame");
    return false;
  }

  anim->bitmap = gbitmap_create_from_png_data(frame_data, frame_size);
  if (!anim->bitmap)
  {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create initial frame bitmap");
    anim->frame_count = 0;
    anim->current_frame_index = 0;
    watchface_set_debug_frame_progress(0, 0);
    return false;
  }

  prv_restore_png_palette_transparency(anim->bitmap, frame_data, frame_size);

  bitmap_layer_set_bitmap(layer, anim->bitmap);
  layer_mark_dirty(bitmap_layer_get_layer(layer));
  watchface_set_debug_frame_progress(0, anim->frame_count);
  return true;
}

void apng_animation_start(APNGAnimation *anim)
{
  APP_LOG(APP_LOG_LEVEL_DEBUG, "Starting animation");

  if (anim->animating)
    return;

  anim->animating = true;

  if (anim->frame_count > 0 && anim->frame_sizes && anim->frame_delays && anim->downloaded_selected_index != UINT8_MAX)
  {
    anim->current_frame_index = 0;
    watchface_set_debug_frame_progress(0, anim->frame_count);
    anim->timer = app_timer_register(1, apng_timer_handler, anim);
    return;
  }

  if (!anim->sequence || !anim->bitmap)
  {
    anim->animating = false;
    watchface_set_debug_frame_progress(0, 0);
    return;
  }

  uint32_t delay;

  gbitmap_sequence_restart(anim->sequence);

  // clear_bitmap(anim->bitmap);

  if (gbitmap_sequence_update_bitmap_next_frame(
          anim->sequence,
          anim->bitmap,
          &delay))
  {
    anim->current_frame_index = 1;
    watchface_set_debug_frame_progress(anim->current_frame_index, anim->resource_frame_count);
    bitmap_layer_set_bitmap(anim->layer, anim->bitmap);
    layer_mark_dirty(bitmap_layer_get_layer(anim->layer));

    anim->timer = app_timer_register(
        delay,
        apng_timer_handler,
        anim);
  }
}

void apng_animation_stop(APNGAnimation *anim)
{

  anim->animating = false;

  if (anim->timer)
  {
    app_timer_cancel(anim->timer);
    anim->timer = NULL;
  }

  if (anim->frame_count > 0 && anim->frame_sizes && anim->downloaded_selected_index != UINT8_MAX)
  {
    anim->current_frame_index = 0;
    watchface_set_debug_frame_progress(0, anim->frame_count);
    prv_reset_to_first_downloaded_frame(anim);
    return;
  }

  if (!anim->sequence || !anim->bitmap)
  {
    watchface_set_debug_frame_progress(0, 0);
    return;
  }

  uint32_t ignored;

  gbitmap_sequence_restart(anim->sequence);

  gbitmap_sequence_update_bitmap_next_frame(
      anim->sequence,
      anim->bitmap,
      &ignored);

  bitmap_layer_set_bitmap(anim->layer, anim->bitmap);
  watchface_set_debug_frame_progress(0, anim->resource_frame_count);
}