CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic
PREFIX ?= $(HOME)/.local
.PHONY: all install clean test
all: obskeypad
obskeypad: obskeypad.c keypad.c keypad.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ obskeypad.c keypad.c $(LDLIBS)
install: obskeypad
	install -Dm755 obskeypad $(DESTDIR)$(PREFIX)/bin/obskeypad
clean:
	rm -f obskeypad test_keypad
test_keypad: test_keypad.c keypad.c keypad.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ test_keypad.c $(LDLIBS)
test: obskeypad test_keypad
	./test_keypad
