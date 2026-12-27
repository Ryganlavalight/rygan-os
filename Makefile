# make                 builds rygan.iso, the file to upload to Proxmox, and bootloader.iso, the same with our own bootloader
# make run             boots rygan.iso in a QEMU window, with disk.img as its disk
# make run-bootloader  does the same with bootloader.iso
# make store           builds the website for the store in build/store
# make test            boots both without a window, uses RYGAN's mouse and keyboard and checks the results
# make clean           removes everything that was built, but not the disk with your files

LIMINE_VERSION := 12.12.0
LIMINE_SHA256  := c79f417dbda8f431c6907f1306da83205fe4200130d7d5011786d290e860ff40
LIMINE         := build/limine-$(LIMINE_VERSION).tar.gz

# The encryption for https. Nobody should write that on their own, so this is Thomas Pornin's library, BearSSL.
BEARSSL_SHA256 := 102a625bd8f6155260867a50c508df8d8c3f796985dd744df1a68e5cd1a79004
BEARSSL        := build/bearssl-0.6.tar.xz

# The kernel has no C library (so the compiler mustn't replace loops with calls to one)
# and no floating point, and lives in the top 2 GiB.
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -fno-stack-protector -fcf-protection=none \
	-fno-tree-loop-distribute-patterns -fno-pic -mcmodel=kernel -mno-red-zone -mgeneral-regs-only
LUA_VERSION := 5.4.7
LUA_SHA256  := 5c39111b3fc4c1c9e56671008955a1730f54a15b95e1f1bd0752b868b929d8e3
LUA         := build/lua-$(LUA_VERSION).tar.gz

LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=0x1000

# Every .c file in programs/ is a program. New ones also need two lines in limine.conf.
PROGRAMS := build/programs/oops build/programs/snake
STORE    := $(patsubst programs/%.c,%,$(wildcard programs/*.c)) lua

.PHONY: all run run-bootloader store test clean
.DELETE_ON_ERROR:

all: rygan.iso bootloader.iso

$(LIMINE):
	mkdir -p build
	curl -fL -o $@ https://github.com/limine-bootloader/limine/releases/download/v$(LIMINE_VERSION)/limine-binary.tar.gz
	echo "$(LIMINE_SHA256)  $@" | sha256sum -c -

$(BEARSSL):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/universe/b/bearssl/bearssl_0.6+dfsg.1.orig.tar.xz
	echo "$(BEARSSL_SHA256)  $@" | sha256sum -c -

# Without the parts that need the processor's special registers, which the kernel leaves alone, or another system.
build/bearssl/bearssl.a: Makefile $(BEARSSL)
	rm -rf build/bearssl
	mkdir -p build/bearssl/objects
	tar -xJf $(BEARSSL) --strip-components=1 -C build/bearssl
	cd build/bearssl/objects && find ../src -name '*.c' | xargs -P 4 -n 8 gcc $(CFLAGS) -U_FORTIFY_SOURCE -I../src -I../inc \
		-DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_RDRAND=0 -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -c
	ar rcs $@ build/bearssl/objects/*.o

build/rygan: Makefile $(wildcard kernel/*) programs/calls.h build/bearssl/bearssl.a
	gcc $(CFLAGS) $(LDFLAGS) -Ibuild/bearssl/inc -T kernel/linker.ld -o $@ $(wildcard kernel/*.c) build/bearssl/bearssl.a

build/programs/%: programs/%.c Makefile $(wildcard programs/*.h) programs/program.ld
	mkdir -p build/programs
	gcc $(CFLAGS) $(LDFLAGS) -T programs/program.ld -o $@ $<

$(LUA):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/lua/lua/tar.gz/refs/tags/v$(LUA_VERSION)
	echo "$(LUA_SHA256)  $@" | sha256sum -c -

# Someone else's program, without any change. It only gets another C library, musl, because that fits in a single file.
build/programs/lua: Makefile $(LUA)
	mkdir -p build/programs build/lua
	tar -xzf $(LUA) --strip-components=1 -C build/lua
	musl-gcc -static -no-pie -O2 -s -DMAKE_LUA -o $@ build/lua/onelua.c -lm

# The website for the store: all programs, and a list with what the first line of each one says about it.
store: $(addprefix build/programs/,$(STORE))
	mkdir -p build/store
	cp $^ programs/licenses.txt build/store/
	for name in $(STORE); do \
	    echo "$$(sha256sum < build/store/$$name | cut -c -64) $$name $$(head -n 1 programs/$$name.[ct]* | cut -c 4-)"; \
	done > build/store/list

# The xorriso options are the ones from Limine's USAGE.md.
# shortcut: boots as a CD only, run `limine bios-install` on the ISO if it ever has to start from a USB stick
rygan.iso: Makefile limine.conf build/rygan $(PROGRAMS) $(LIMINE)
	mkdir -p build/iso/boot/limine build/iso/EFI/BOOT
	cp build/rygan $(PROGRAMS) build/iso/boot/
	cp limine.conf build/iso/boot/limine/
	cp build/bearssl/LICENSE.txt build/iso/boot/bearssl-license.txt
	tar -xzf $(LIMINE) --strip-components=1 -C build/iso/boot/limine $(addprefix limine-binary/,limine-bios.sys limine-bios-cd.bin limine-uefi-cd.bin LICENSE)
	tar -xzf $(LIMINE) --strip-components=1 -C build/iso/EFI/BOOT limine-binary/BOOTX64.EFI
	xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table -hfsplus \
		-apm-block-size 2048 --efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		build/iso -o $@

# RYGAN and its programs are in the bootloader's file, too. The CD holds that file as a floppy disk, because that's when the
# BIOS starts it like any other disk: with the first 512 bytes.
bootloader.iso: Makefile $(wildcard bootloader/*) kernel/limine.h build/rygan $(PROGRAMS)
	mkdir -p build/bootloader/cd
	strip -o build/bootloader/rygan build/rygan
	gcc $(CFLAGS) $(LDFLAGS) '-DPROGRAMS(X)=$(patsubst build/programs/%,X(%),$(PROGRAMS))' -T bootloader/boot.ld \
		-o build/bootloader/cd/floppy.img bootloader/boot.S bootloader/main.c
	truncate -s 1440K build/bootloader/cd/floppy.img
	xorriso -as mkisofs -b floppy.img build/bootloader/cd -o $@

disk.img:
	truncate -s 64M $@

PC := qemu-system-x86_64 -m 512 -boot d -drive file=disk.img,format=raw -rtc base=localtime \
	-nic user,model=e1000,hostfwd=tcp:127.0.0.1:8080-:80

run: rygan.iso disk.img
	$(PC) -cdrom rygan.iso

run-bootloader: bootloader.iso disk.img
	$(PC) -cdrom bootloader.iso

test: rygan.iso bootloader.iso store
	sh test-network.sh & network=$$!; sh test-files.sh & files=$$!; sh test-programs.sh & programs=$$!; \
	    sh test.sh; desktop=$$?; wait $$network && wait $$files && wait $$programs && exit $$desktop

clean:
	rm -rf build rygan.iso bootloader.iso
