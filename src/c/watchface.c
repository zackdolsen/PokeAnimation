#include <pebble.h>
#include "watchface.h"
#include "Animation.h"
#include "clock.h"
#include "config.h"
#include "status.h"
#include "pokemon.h"

static Window *s_window;
static Layer *s_window_layer;
static GRect s_window_bounds;
static BitmapLayer *s_background_layer;
static Layer *s_overlay_layer;
static Layer *s_debug_layer;
static TextLayer *s_debug_text_layer;
static bool s_unit_testing = false;
static char s_debug_text[24] = "Frame -/-";

static APNGAnimation s_pokemon_animation;

static void prv_load_background(BitmapLayer *background_layer);
static void prv_config_selection_handler(const PokemonConfig *pokemon);

static void prv_overlay_update_proc(Layer *layer, GContext *ctx) {
  // no-op for now; overlay exists for child layers only
}

static void prv_debug_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, GRect(bounds.size.w / 2, 0, 1, bounds.size.h), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h / 2, bounds.size.w, 1), 0, GCornerNone);
}

static void prv_update_debug_text(uint16_t current_frame, uint16_t frame_count) {
  if (!s_unit_testing || !s_debug_text_layer) {
    return;
  }

  if (frame_count == 0) {
    snprintf(s_debug_text, sizeof(s_debug_text), "Frame -/-");
  } else {
    uint16_t display_current = current_frame;
    if (display_current > frame_count) {
      display_current = frame_count;
    }
    snprintf(s_debug_text, sizeof(s_debug_text), "Frame %u/%u", (unsigned)display_current, (unsigned)frame_count);
  }

  text_layer_set_text(s_debug_text_layer, s_debug_text);
  layer_mark_dirty(text_layer_get_layer(s_debug_text_layer));
}

static void prv_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  s_window_layer = window_layer;
  s_window_bounds = layer_get_bounds(window_layer);

  GRect bounds = s_window_bounds;

  s_background_layer = bitmap_layer_create(bounds);
  bitmap_layer_set_compositing_mode(s_background_layer, GCompOpSet);
  layer_add_child(window_layer, bitmap_layer_get_layer(s_background_layer));

  prv_load_background(s_background_layer);

  const PokemonConfig *pokemon = config_get_pokemon();
  pokemon_init(&s_pokemon_animation, window_layer, bounds, pokemon->resource_id, pokemon->x_offset, pokemon->y_offset);

  s_overlay_layer = layer_create(bounds);
  layer_set_update_proc(s_overlay_layer, prv_overlay_update_proc);
  layer_add_child(window_layer, s_overlay_layer);

  clock_init(s_overlay_layer);
  clock_set_minute_handler(pokemon_restart_animation);
  status_init(s_overlay_layer, s_unit_testing);

  if (s_unit_testing) {
    s_debug_layer = layer_create(bounds);
    layer_set_update_proc(s_debug_layer, prv_debug_update_proc);
    layer_add_child(window_layer, s_debug_layer);

    s_debug_text_layer = text_layer_create(GRect(4, bounds.size.h - 44, bounds.size.w - 8, 18));
    text_layer_set_background_color(s_debug_text_layer, GColorClear);
    text_layer_set_text_color(s_debug_text_layer, GColorWhite);
    text_layer_set_font(s_debug_text_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
    text_layer_set_text_alignment(s_debug_text_layer, GTextAlignmentCenter);
    text_layer_set_text(s_debug_text_layer, s_debug_text);
    layer_add_child(window_layer, text_layer_get_layer(s_debug_text_layer));
  }

  prv_config_selection_handler(config_get_pokemon());
}

static void prv_load_background(BitmapLayer *background_layer) {
  bitmap_layer_set_background_color(background_layer, GColorDarkGray);
}

static void prv_window_unload(Window *window) {
  status_deinit();
  clock_deinit();
  pokemon_deinit(&s_pokemon_animation);
  if (s_background_layer) {
    bitmap_layer_destroy(s_background_layer);
    s_background_layer = NULL;
  }
  if (s_overlay_layer) {
    layer_destroy(s_overlay_layer);
    s_overlay_layer = NULL;
  }
  if (s_debug_layer) {
    layer_destroy(s_debug_layer);
    s_debug_layer = NULL;
  }
  if (s_debug_text_layer) {
    text_layer_destroy(s_debug_text_layer);
    s_debug_text_layer = NULL;
  }
}

static void prv_config_selection_handler(const PokemonConfig *pokemon) {
  if (!s_window_layer) {
    return;
  }

  uint16_t frame_count = 0;
  const size_t *frame_sizes = NULL;
  const uint32_t *frame_delays = NULL;
  if (config_get_downloaded_frame_sequence(&frame_count, &frame_sizes, &frame_delays, pokemon->selected_index)) {
    bool ok = pokemon_set_animation_from_frame_sequence(
        &s_pokemon_animation,
        s_window_layer,
        s_window_bounds,
        frame_sizes,
        frame_delays,
        frame_count,
        pokemon->selected_index,
        pokemon->x_offset,
        pokemon->y_offset);
    if (ok) {
      apng_animation_start(&s_pokemon_animation);
      return;
    }
  }

  size_t png_size = 0;
  const uint8_t *png_view = NULL;
  if (config_get_downloaded_image_view(&png_view, &png_size, pokemon->selected_index) && png_view && png_size > 0) {
    bool ok = pokemon_set_animation_from_png_data(
        &s_pokemon_animation,
        s_window_layer,
        s_window_bounds,
        png_view,
        png_size,
        pokemon->x_offset,
        pokemon->y_offset);
    if (ok) {
      pokemon_restart_animation();
      return;
    }
  }

  uint8_t *png_data = config_get_downloaded_image(&png_size);
  if (png_data && png_size > 0) {
    bool ok = pokemon_set_animation_from_png_data(
        &s_pokemon_animation,
        s_window_layer,
        s_window_bounds,
        png_data,
        png_size,
        pokemon->x_offset,
        pokemon->y_offset);
    free(png_data);
    if (ok) {
      pokemon_restart_animation();
      return;
    }
  }

  // Keep the previous successful animation visible until new data is ready.
}

void watchface_init(bool unit_testing) {
  s_unit_testing = unit_testing;
  config_set_selected_handler(prv_config_selection_handler);
  config_init();

  APP_LOG(APP_LOG_LEVEL_DEBUG, "max size left is %d", persist_get_max_size());
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers){
      .load = prv_window_load,
      .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);
}

void watchface_deinit(void) {
  config_deinit();
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
}

void watchface_set_debug_frame_progress(uint16_t current_frame, uint16_t frame_count) {
  prv_update_debug_text(current_frame, frame_count);
}
