#include <sys/socket.h>
// Access the private file descriptor to substitute a pipe for hidraw.
#include "keypad.c"
#include <assert.h>

int main(void)
{
    int p[2];
    assert(socketpair(AF_UNIX, SOCK_DGRAM, 0, p) == 0);
    fd = p[1];
    assert(keypad_set_led(-1, 0) == -1);
    assert(keypad_set_led(12, 0) == -1);
    uint8_t table[64] = {0xaa, 19, 58, 0, 0, 0, 0, 0, 0xff, 0x12, 0x34};
    const int offsets[] = {0,3,6,9, 21,24,27,30, 42,45,48,51};
    for (int i = 1; i < KEYPAD_KEYS; ++i)
        table[8 + offsets[i] + 2] = i;
    uint32_t rgb[KEYPAD_KEYS];
    assert(write(p[0], table, 64) == 64);
    assert(!keypad_read_leds(rgb) && rgb[0] == 0xff1234);
    for (int i = 1; i < KEYPAD_KEYS; ++i)
        assert(rgb[i] == (uint32_t)i);
    assert(read(p[0], table, 64) == 64 && table[1] == 19);
    assert(!keypad_set_led(11, 0xab123456));
    uint8_t rgb_ack[64] = {0xaa, 20, 1, 51};
    rgb_ack[3] = 3; // stale response for another slot
    assert(write(p[0], rgb_ack, 64) == 64);
    rgb_ack[3] = 51;
    assert(write(p[0], rgb_ack, 64) == 64);
    assert(!keypad_flush());
    assert(!keypad_set_led(11, 0xff123456));
    assert(!keypad_flush());
    keypad_set_all(0);
    for (int i = 0; i < KEYPAD_KEYS; ++i) {
        rgb_ack[3] = offsets[i];
        assert(write(p[0], rgb_ack, 64) == 64);
    }
    assert(!keypad_flush());
    keypad_close();

    uint8_t data[64], expected[64] = {6,20,3,51,0,0,0,0,0x12,0x34,0x56};
    assert(read(p[0], data, 64) == 64);
    assert(!memcmp(data, expected, 64));
    for (int i = 0; i < 12; ++i) {
        assert(read(p[0], data, 64) == 64);
        assert(data[3] == offsets[i] && !data[8] && !data[9] && !data[10]);
    }
    assert(recv(p[0], data, 64, MSG_DONTWAIT) < 0 && errno == EAGAIN);
    close(p[0]);

    assert(socketpair(AF_UNIX, SOCK_DGRAM, 0, p) == 0);
    fd = p[1];
    uint8_t reply[64] = {0xaa, 10, 11, 0, 0, 1, 0, 4, 4, 3, 3, 0, 8, 255, 255, 255};
    uint8_t event[64] = {0xaa, 0xfa};
    assert(write(p[0], event, 64) == 64);
    assert(write(p[0], reply, 64) == 64);
    uint8_t ack[64] = {0xaa, 11, 1};
    assert(write(p[0], ack, 64) == 64);
    reply[7] = 12;
    assert(write(p[0], reply, 64) == 64);
    assert(!keypad_set_mode(KEYPAD_CUSTOM));
    assert(read(p[0], data, 64) == 64 && data[1] == 10);
    assert(read(p[0], data, 64) == 64);
    assert(data[0] == 6 && data[1] == 11 && data[2] == 11);
    assert(!memcmp(data + 5, reply + 5, 11));
    assert(read(p[0], data, 64) == 64 && data[1] == 10);
    assert(write(p[0], reply, 64) == 64);
    assert(!keypad_set_mode(KEYPAD_CUSTOM));
    assert(read(p[0], data, 64) == 64 && data[1] == 10);
    assert(recv(p[0], data, 64, MSG_DONTWAIT) < 0 && errno == EAGAIN);
    assert(keypad_set_brightness(5) == -1);
    reply[8] = 0;
    assert(write(p[0], reply, 64) == 64);
    assert(write(p[0], ack, 64) == 64);
    reply[8] = 4;
    assert(write(p[0], reply, 64) == 64);
    assert(!keypad_set_brightness(4));
    assert(read(p[0], data, 64) == 64 && data[1] == 10);
    assert(read(p[0], data, 64) == 64 && data[1] == 11);
    assert(!memcmp(data + 5, reply + 5, 11));
    assert(read(p[0], data, 64) == 64 && data[1] == 10);
    assert(write(p[0], reply, 64) == 64);
    assert(write(p[0], ack, 64) == 64);
    reply[7] = 4;
    reply[8] = 0;
    assert(write(p[0], reply, 64) == 64);
    assert(keypad_set_mode(KEYPAD_TIDAL) == -1 && errno == EIO);
    keypad_close();
    close(p[0]);
}
