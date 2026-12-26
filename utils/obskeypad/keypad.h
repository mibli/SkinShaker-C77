#pragma once
#include <stdint.h>

enum { KEYPAD_KEYS = 12 };

// One device per process. Errors return -1 and set errno.
int keypad_open(void);
int keypad_set_led(int key, uint32_t rgb); // 0..11, low 24 bits are RRGGBB
void keypad_set_all(uint32_t rgb);
int keypad_flush(void);
void keypad_close(void);

enum { KEYPAD_HORIZONTAL = 4, KEYPAD_VERTICAL = 5, KEYPAD_CUSTOM = 12,
       KEYPAD_TIDAL = KEYPAD_HORIZONTAL };
int keypad_get_mode(void); // current mode or -1
int keypad_set_mode(int mode); // explicit, potentially persistent
int keypad_get_lighting(int *mode, int *brightness);
int keypad_set_brightness(int level); // 0..4, potentially persistent
int keypad_read_leds(uint32_t rgb[KEYPAD_KEYS]);
