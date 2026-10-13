#include <pebble.h>
#include "config.h"
#include "pokemon.h"

static BitmapLayer *s_sprite_layer;
static APNGAnimation *s_animation;

static void prv_destroy_sprite_layer(void) {
  if (s_sprite_layer) {
    layer_remove_from_parent(bitmap_layer_get_layer(s_sprite_layer));
    bitmap_layer_destroy(s_sprite_layer);
    s_sprite_layer = NULL;
  }
}

static GRect prv_sprite_frame(GSize sprite_size, GRect parent_bounds, int16_t x_offset, int16_t y_offset) {
  return GRect(
      (parent_bounds.size.w - sprite_size.w) / 2 + x_offset,
      (parent_bounds.size.h - sprite_size.h) / 2 + y_offset,
      sprite_size.w,
      sprite_size.h);
}

static void prv_create_sprite_layer(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, GSize sprite_size) {
  GRect sprite_frame = prv_sprite_frame(sprite_size, parent_bounds, anim->x_offset, anim->y_offset);

  s_sprite_layer = bitmap_layer_create(sprite_frame);
  bitmap_layer_set_compositing_mode(s_sprite_layer, GCompOpSet);
  layer_add_child(parent_layer, bitmap_layer_get_layer(s_sprite_layer));
}

void pokemon_set_animation(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, uint32_t resource_id, int16_t x_offset, int16_t y_offset) {
  anim->resource_id = resource_id;
  anim->x_offset = x_offset;
  anim->y_offset = y_offset;

  apng_animation_stop(anim);
  prv_destroy_sprite_layer();

  GBitmapSequence *temp_sequence = gbitmap_sequence_create_with_resource(anim->resource_id);
  GSize sprite_size = gbitmap_sequence_get_bitmap_size(temp_sequence);
  gbitmap_sequence_destroy(temp_sequence);

  prv_create_sprite_layer(anim, parent_layer, parent_bounds, sprite_size);
  apng_animation_load(anim, s_sprite_layer, anim->resource_id);
  apng_animation_start(anim);
}

bool pokemon_set_animation_from_png_data(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, const uint8_t *png_data, size_t png_data_size, int16_t x_offset, int16_t y_offset) {
  anim->resource_id = 0;
  anim->x_offset = x_offset;
  anim->y_offset = y_offset;

  GBitmap *temp_bitmap = gbitmap_create_from_png_data(png_data, png_data_size);
  if (!temp_bitmap) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create temp bitmap for size");
    return false;
  }

  GSize sprite_size = gbitmap_get_bounds(temp_bitmap).size;
  gbitmap_destroy(temp_bitmap);

  // Only replace the current sprite after validating the new image decodes.
  apng_animation_stop(anim);
  prv_destroy_sprite_layer();

  prv_create_sprite_layer(anim, parent_layer, parent_bounds, sprite_size);
  bool ok = apng_animation_load_png_data(anim, s_sprite_layer, png_data, png_data_size);
  return ok;
}

bool pokemon_set_animation_from_frame_sequence(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, const size_t *frame_sizes, const uint32_t *frame_delays, uint16_t frame_count, uint8_t selected_index, int16_t x_offset, int16_t y_offset) {
  anim->resource_id = 0;
  anim->x_offset = x_offset;
  anim->y_offset = y_offset;

  if (frame_count == 0 || !frame_sizes || !frame_delays) {
    return false;
  }

  uint8_t *first_frame_data = NULL;
  size_t first_frame_size = 0;
  if (!config_get_downloaded_frame_data(0, &first_frame_data, &first_frame_size, selected_index)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to load first persisted frame for sizing");
    return false;
  }

  GBitmap *temp_bitmap = gbitmap_create_from_png_data(first_frame_data, first_frame_size);
  if (!temp_bitmap) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create temp bitmap for first frame");
    return false;
  }

  GSize sprite_size = gbitmap_get_bounds(temp_bitmap).size;
  gbitmap_destroy(temp_bitmap);

  // Only replace the current sprite after validating the first frame decodes.
  apng_animation_stop(anim);
  prv_destroy_sprite_layer();

  prv_create_sprite_layer(anim, parent_layer, parent_bounds, sprite_size);
  bool ok = apng_animation_load_frame_sequence(anim, s_sprite_layer, frame_sizes, frame_delays, frame_count, selected_index);
  return ok;
}

void pokemon_init(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, uint32_t resource_id, int16_t x_offset, int16_t y_offset) {
  s_animation = anim;
  pokemon_set_animation(anim, parent_layer, parent_bounds, resource_id, x_offset, y_offset);
}

void pokemon_restart_animation(void) {
  if (!s_animation) {
    return;
  }

  // Downloaded frame sequences are intended to play once.
  // This callback is wired to minute ticks; skip restarts entirely for frame data.
  if (s_animation->frame_count > 0) {
    return;
  }

  apng_animation_stop(s_animation);
  apng_animation_start(s_animation);
}

void pokemon_deinit(APNGAnimation *anim) {
  apng_animation_stop(anim);
  if (anim->sequence) {
    gbitmap_sequence_destroy(anim->sequence);
    anim->sequence = NULL;
  }
  if (anim->bitmap) {
    gbitmap_destroy(anim->bitmap);
    anim->bitmap = NULL;
  }
  prv_destroy_sprite_layer();
  s_animation = NULL;
}

void pokemon_update_state(void) {
  // TODO: add evolution and state logic here.
}
