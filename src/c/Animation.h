#pragma once
#include <pebble.h>

typedef struct {
  GBitmapSequence *sequence;
  GBitmap *bitmap;
  BitmapLayer *layer;
  AppTimer *timer;
  bool animating;
  uint32_t resource_id;
  int16_t x_offset;
  int16_t y_offset;
  const uint8_t * const *frame_datas;
  const size_t *frame_sizes;
  const uint32_t *frame_delays;
  uint16_t frame_count;
  uint16_t current_frame_index;
    uint16_t resource_frame_count;
} APNGAnimation;

void apng_animation_load(
    APNGAnimation *anim,
    BitmapLayer *layer,
    uint32_t resource_id);

bool apng_animation_load_png_data(
    APNGAnimation *anim,
    BitmapLayer *layer,
    const uint8_t *png_data,
    size_t png_data_size);

bool apng_animation_load_frame_sequence(
    APNGAnimation *anim,
    BitmapLayer *layer,
    const uint8_t * const *frame_datas,
    const size_t *frame_sizes,
    const uint32_t *frame_delays,
    uint16_t frame_count);

void apng_animation_start(APNGAnimation *anim);

void apng_animation_stop(APNGAnimation *anim);
