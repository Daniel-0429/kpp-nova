# k7touchd - Kindle 7 (ARMv7, Linux 3.0.35) bottom-bar touch daemon.
#
#   make            cross-build the static ARM binary
#   make selftest   host build + run the frame state-machine tests
#   make clean
#
# Static musl linking is deliberate: the Kindle rootfs is read-only and has
# glibc 2.20, so nothing has to be installed or replaced.

ZIG     ?= zig
TARGET  ?= arm-linux-musleabi
CC      ?= cc

CFLAGS  ?= -O2 -Wall -Wextra
LDFLAGS ?= -static -s

all: k7touchd

k7touchd: k7touchd.c
	$(ZIG) cc -target $(TARGET) $(CFLAGS) $(LDFLAGS) -o $@ $<

# Host-side tests: no root, no device, no uinput.  The test includes
# k7touchd.c and substitutes the uinput fd with a pipe.
k7touchd_selftest: k7touchd_selftest.c k7touchd.c
	$(CC) -O1 -Wall -Wextra -o $@ $<

selftest: k7touchd_selftest
	./k7touchd_selftest

clean:
	rm -f k7touchd k7touchd_selftest

.PHONY: all selftest clean
