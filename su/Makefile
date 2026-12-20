# Unix-socket su for vivo Y53s (CVE-2026-43499 late-load root)
# sud : root daemon, listens on /data/local/tmp/.sud.sock
# su  : client, relays stdio (su -c "cmd" for one-shot)
CC      ?= aarch64-linux-musl-gcc
CFLAGS  ?= -O2 -static

.PHONY: all clean
all: sud su

sud: sud.c
	$(CC) $(CFLAGS) -o $@ $<

su: su.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f sud su
