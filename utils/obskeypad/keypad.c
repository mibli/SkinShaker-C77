#include <poll.h>
#include "keypad.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

// Vendor layout 36ae:2473 reserves slots 4..6 and 11..13 for encoders.
enum { RGB_TABLE_BYTES = 18 * 3 };
static const uint8_t slots[KEYPAD_KEYS] = {0,1,2,3, 7,8,9,10, 14,15,16,17};

static int fd = -1;
static uint32_t colors[KEYPAD_KEYS];
static unsigned known, dirty;

int keypad_open(void)
{
    const char *path = getenv("OBS_KEYPAD_DEVICE");
    if (fd >= 0) {
        errno = EBUSY;
        return -1;
    }
    if (!path || !*path) {
        errno = ENOENT;
        return -1;
    }
    int dev = open(path, O_RDWR | O_CLOEXEC);
    if (dev < 0)
        return -1;

    // Match the K12 vendor collection, including its 64-byte output report.
    static const unsigned char descriptor[] = {
        0x06,0x00,0xff,0x09,0x02,0xa1,0x01,0x19,0x00,0x2a,0xff,0x00,
        0x15,0x00,0x26,0xff,0x00,0x75,0x08,0x95,0x40,0x81,0x00,0x19,
        0x00,0x2a,0xff,0x00,0x91,0x00,0xc0
    };
    struct hidraw_devinfo info;
    struct hidraw_report_descriptor report = { .size = sizeof descriptor };
    int size;
    if (ioctl(dev, HIDIOCGRAWINFO, &info) == 0 &&
        ioctl(dev, HIDIOCGRDESCSIZE, &size) == 0 &&
        ioctl(dev, HIDIOCGRDESC, &report) == 0) {
        if (info.vendor == 0x36ae && info.product == 0x2473 &&
            size == sizeof descriptor &&
            !memcmp(report.value, descriptor, sizeof descriptor)) {
            fd = dev;
            return 0;
        }
        errno = ENODEV;
    }
    int error = errno;
    close(dev);
    errno = error;
    return -1;
}

int keypad_set_led(int key, uint32_t rgb)
{
    if (key < 0 || key >= KEYPAD_KEYS) {
        errno = EINVAL;
        return -1;
    }
    rgb &= 0xffffffu;
    unsigned bit = 1u << key;
    if (!(known & bit) || colors[key] != rgb) {
        colors[key] = rgb;
        dirty |= bit;
        known |= bit;
    }
    return 0;
}

void keypad_set_all(uint32_t rgb)
{
    for (int i = 0; i < KEYPAD_KEYS; ++i)
        keypad_set_led(i, rgb);
}

static int send_report(const uint8_t packet[64])
{
    ssize_t n;
    do {
        n = write(fd, packet, 64);
    } while (n < 0 && errno == EINTR);
    if (n < 0)
        return -1;
    if (n != 64) {
        errno = EIO;
        return -1;
    }
    return 0;
}

// Serialize lighting requests so the next query cannot overwrite a pending write.
static int receive_light(int command, int offset, uint8_t *block)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };
    for (int i = 0; i < 16; ++i) {
        int ready = poll(&p, 1, 250);
        if (ready < 0)
            return -1;
        if (!ready)
            break;
        uint8_t reply[64];
        ssize_t n = read(fd, reply, sizeof reply);
        if (n < 0)
            return -1;
        if (n < 2 || reply[0] != 0xaa) {
            errno = EPROTO;
            return -1;
        }
        if (reply[1] != command)
            continue;
        if (command == 20) {
            if (n < 5 || reply[2] != 1) {
                errno = EPROTO;
                return -1;
            }
            if (reply[3] != offset || reply[4] != 0)
                continue;
        }
        if (command == 19) {
            if (n < 8 + RGB_TABLE_BYTES || reply[2] != 58 || reply[3] || reply[4]) {
                errno = EPROTO;
                return -1;
            }
            memcpy(block, reply + 8, RGB_TABLE_BYTES);
            return 0;
        }
        if (!block)
            return 0;
        if (n < 16 || reply[2] != 11) {
            errno = EPROTO;
            return -1;
        }
        memcpy(block, reply + 5, 11);
        return 0;
    }
    errno = ETIMEDOUT;
    return -1;
}

int keypad_read_leds(uint32_t rgb[KEYPAD_KEYS])
{
    const uint8_t query[64] = {6, 19, 58};
    uint8_t table[RGB_TABLE_BYTES];
    if (send_report(query) || receive_light(19, 0, table))
        return -1;
    for (int i = 0; i < KEYPAD_KEYS; ++i) {
        const uint8_t *color = table + 3 * slots[i];
        rgb[i] = color[0] << 16 | color[1] << 8 | color[2];
    }
    return 0;
}

int keypad_flush(void)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    for (int i = 0; i < KEYPAD_KEYS; ++i) {
        if (!(dirty & (1u << i)))
            continue;
        // sdcx-keypad protocol §3.4, single-key RGB at the firmware slot offset.
        uint8_t offset = 3 * slots[i];
        uint32_t rgb = colors[i];
        uint8_t packet[64] = { 6, 20, 3, offset, 0, 0, 0, 0,
                               rgb >> 16, rgb >> 8, rgb };
        if (send_report(packet) || receive_light(20, offset, NULL))
            return -1;
        dirty &= ~(1u << i);
    }
    return 0;
}

void keypad_close(void)
{
    if (fd >= 0)
        close(fd);
    fd = -1;
    known = dirty = 0;
}

static int read_light(uint8_t block[11])
{
    const uint8_t query[64] = {6, 10};
    return send_report(query) ? -1 : receive_light(10, 0, block);
}

int keypad_get_lighting(int *mode, int *brightness)
{
    uint8_t block[11];
    if (read_light(block))
        return -1;
    *mode = block[2];
    *brightness = block[3];
    return 0;
}

int keypad_get_mode(void)
{
    int mode, brightness;
    return keypad_get_lighting(&mode, &brightness) ? -1 : mode;
}

static int update_light(int field, int value)
{
    uint8_t packet[64] = {6, 11, 11}, actual[11];
    if (read_light(packet + 5))
        return -1;
    if (packet[field] == value)
        return 0;
    packet[field] = value;
    if (send_report(packet))
        return -1;
    dirty |= known;
    if (receive_light(11, 0, NULL) || read_light(actual))
        return -1;
    if (memcmp(actual, packet + 5, sizeof actual)) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int keypad_set_mode(int mode)
{
    if (mode != KEYPAD_CUSTOM && mode != KEYPAD_HORIZONTAL && mode != KEYPAD_VERTICAL) {
        errno = EINVAL;
        return -1;
    }
    return update_light(7, mode);
}

int keypad_set_brightness(int level)
{
    if (level < 0 || level > 4) {
        errno = EINVAL;
        return -1;
    }
    return update_light(8, level);
}
