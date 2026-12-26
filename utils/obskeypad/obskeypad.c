#include "keypad.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_rgb(const char *hex, uint32_t *rgb)
{
    if (*hex == '#')
        ++hex;
    if (strlen(hex) != 6 || strspn(hex, "0123456789abcdefABCDEF") != 6)
        return -1;
    *rgb = strtoul(hex, NULL, 16);
    return 0;
}

static int set(const char *target, const char *hex)
{
    uint32_t rgb;
    if (parse_rgb(hex, &rgb))
        return -1;
    if (!strcmp(target, "all")) {
        keypad_set_all(rgb);
        return 0;
    }
    if (!*target || strspn(target, "0123456789") != strlen(target))
        return -1;
    unsigned long key = strtoul(target, NULL, 10);
    return key < KEYPAD_KEYS ? keypad_set_led(key, rgb) : -1;
}

int main(int argc, char **argv)
{
    uint32_t desired[KEYPAD_KEYS];
    int frame = argc == KEYPAD_KEYS + 2 && !strcmp(argv[1], "--frame");
    if (frame) {
        for (int i = 0; i < KEYPAD_KEYS; ++i)
            if (parse_rgb(argv[i+2], &desired[i])) {
                fprintf(stderr, "Invalid colour at key %d\n", i);
                return 2;
            }
    }
    int leds = argc == 2 && !strcmp(argv[1], "--leds");
    int probe = argc == 2 && !strcmp(argv[1], "--probe");
    int mode = argc >= 2 && !strcmp(argv[1], "--mode");
    int adjust = argc == 3 && !strcmp(argv[1], "--brightness") &&
                 strlen(argv[2]) == 1 && strchr("01234", argv[2][0]);
    int requested = -1;
    if (mode && argc == 3) {
        if (!strcmp(argv[2], "custom"))
            requested = KEYPAD_CUSTOM;
        if (!strcmp(argv[2], "vertical"))
            requested = KEYPAD_VERTICAL;
        if (!strcmp(argv[2], "horizontal") || !strcmp(argv[2], "tidal"))
            requested = KEYPAD_HORIZONTAL;
    }
    if (!frame && !leds && !probe && !adjust && (mode ? (argc != 2 && requested < 0)
                        : (argc != 3 || set(argv[1], argv[2])))) {
        fprintf(stderr, "Usage: obskeypad --frame RRGGBB... | --probe | --leds | --mode [custom|horizontal|vertical|tidal] | --brightness 0..4 | <0..11|all> '#RRGGBB'\n");
        return 2;
    }
    if (keypad_open()) {
        perror("Opening K12 via OBS_KEYPAD_DEVICE");
        return 1;
    }
    int result = 0;
    if (probe)
        puts("K12 36ae:2473 vendor HID opened read/write");
    else if (frame) {
        uint32_t current[KEYPAD_KEYS];
        if (keypad_read_leds(current)) {
            perror("Reading K12 LED table");
            result = 1;
        } else {
            for (int i = 0; i < KEYPAD_KEYS; ++i)
                if (current[i] != desired[i])
                    keypad_set_led(i, desired[i]);
            if (keypad_flush()) {
                perror("Writing K12 frame");
                result = 1;
            }
        }
    } else if (leds) {
        uint32_t rgb[KEYPAD_KEYS];
        if (keypad_read_leds(rgb)) {
            perror("Reading K12 LED table");
            result = 1;
        } else {
            for (int i = 0; i < KEYPAD_KEYS; ++i)
                printf("%2d #%06x\n", i, (unsigned)rgb[i]);
        }
    } else if (mode || adjust) {
        int current, brightness;
        if ((adjust && keypad_set_brightness(argv[2][0] - '0')) ||
            (requested >= 0 && keypad_set_mode(requested))) {
            perror("K12 lighting update or verification failed");
            result = 1;
        }
        if (keypad_get_lighting(&current, &brightness)) {
            perror("Reading K12 lighting");
            result = 1;
        } else {
            printf("Mode %d (%s), brightness %d/4\n", current,
                   current == KEYPAD_CUSTOM ? "Custom" :
                   current == KEYPAD_HORIZONTAL ? "Horizontal flow" :
                   current == KEYPAD_VERTICAL ? "Vertical flow" : "other", brightness);
        }
    } else if (keypad_flush()) {
        perror("Writing K12 LED report");
        result = 1;
    }
    keypad_close();
    return result;
}
