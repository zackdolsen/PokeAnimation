#define UNIT_TESTING 1

#include <pebble.h>
#include "watchface.h"

int main(void) {
  watchface_init(UNIT_TESTING == 1);
  app_event_loop();
  watchface_deinit();
  return 0;
}