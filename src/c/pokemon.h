#pragma once

#include <pebble.h>
#include "Animation.h"

void pokemon_init(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, uint32_t resource_id, int16_t x_offset, int16_t y_offset);
void pokemon_set_animation(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, uint32_t resource_id, int16_t x_offset, int16_t y_offset);
bool pokemon_set_animation_from_png_data(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, const uint8_t *png_data, size_t png_data_size, int16_t x_offset, int16_t y_offset);
bool pokemon_set_animation_from_frame_sequence(APNGAnimation *anim, Layer *parent_layer, GRect parent_bounds, const uint8_t * const *frame_datas, const size_t *frame_sizes, const uint32_t *frame_delays, uint16_t frame_count, int16_t x_offset, int16_t y_offset);
void pokemon_deinit(APNGAnimation *anim);
void pokemon_restart_animation(void);
void pokemon_update_state(void);
