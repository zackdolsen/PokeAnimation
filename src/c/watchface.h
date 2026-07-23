#pragma once

#include <stdbool.h>
#include <stdint.h>

void watchface_init(bool unit_testing);
void watchface_deinit(void);
void watchface_set_debug_frame_progress(uint16_t current_frame, uint16_t frame_count);
