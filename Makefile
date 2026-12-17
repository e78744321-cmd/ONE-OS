CC = aarch64-linux-gnu-gcc

CFLAGS = -Wall -Wextra -O2 \
         -ffreestanding \
         -fno-stack-protector \
         -fno-pic \
         -fno-pie \
         -nostdlib \
         -nostartfiles \
         -mgeneral-regs-only \
         -march=armv8-a

LDFLAGS = -T linker.ld -nostdlib -static \
          -Wl,--build-id=none

all: build/oneos.elf

build/oneos.elf: boot/start.S kernel/main.c linker.ld
	mkdir -p build
	$(CC) $(CFLAGS) $(LDFLAGS) \
		boot/start.S kernel/main.c -o build/oneos.elf

clean:
	rm -rf build
