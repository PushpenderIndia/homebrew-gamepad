PREFIX ?= /usr/local
CFLAGS ?= -O2

gamepad-wake: src/gamepad-wake.c
	$(CC) $(CFLAGS) -Wall -Wextra -o $@ $< -framework IOKit -framework CoreFoundation

install: gamepad-wake
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 gamepad-wake $(DESTDIR)$(PREFIX)/bin/

clean:
	rm -f gamepad-wake

.PHONY: install clean
