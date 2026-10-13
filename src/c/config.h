#pragma once

#include <pebble.h>

typedef struct {
  uint8_t selected_index;
  uint32_t resource_id;
  int16_t x_offset;
  int16_t y_offset;
} PokemonConfig;

typedef void (*PokemonSelectedHandler)(const PokemonConfig *pokemon);

void config_init(void);
void config_deinit(void);
const PokemonConfig *config_get_pokemon(void);
uint8_t *config_get_downloaded_image(size_t *out_size);
bool config_get_downloaded_image_view(const uint8_t **out_data, size_t *out_size, uint8_t selected_index);
bool config_get_downloaded_frame_sequence(
    uint16_t *out_frame_count,
    const size_t **out_frame_sizes,
    const uint32_t **out_frame_delays,
    uint8_t selected_index);
bool config_get_downloaded_frame_data(
    uint16_t frame_index,
    uint8_t **out_data,
    size_t *out_size,
    uint8_t selected_index);
void config_release_downloaded_frame_data(uint16_t frame_index, uint8_t selected_index);
void config_set_pokemon(uint32_t resource_id, int16_t x_offset, int16_t y_offset);
void config_set_selected_handler(PokemonSelectedHandler handler);
void config_select_pokemon_by_index(uint8_t selected_index);
