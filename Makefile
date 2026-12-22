# make        builds rygan.iso, the file to upload to Proxmox
# make run    boots it in a QEMU window
# make test   boots it without a window and checks that the kernel says hello
# make clean  removes everything that was built

LIMINE_VERSION := 12.12.0
LIMINE_SHA256  := c79f417dbda8f431c6907f1306da83205fe4200130d7d5011786d290e860ff40
LIMINE         := build/limine-$(LIMINE_VERSION).tar.gz

# The kernel has no C library and no floating point, and lives in the top 2 GiB.
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -fno-stack-protector -fcf-protection=none \
	-fno-pic -mcmodel=kernel -mno-red-zone -mgeneral-regs-only
LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=0x1000 -T kernel/linker.ld

.PHONY: all run test clean
.DELETE_ON_ERROR:

all: rygan.iso

$(LIMINE):
	mkdir -p build
	curl -fL -o $@ https://github.com/limine-bootloader/limine/releases/download/v$(LIMINE_VERSION)/limine-binary.tar.gz
	echo "$(LIMINE_SHA256)  $@" | sha256sum -c -

build/rygan: Makefile $(wildcard kernel/*)
	mkdir -p build
	gcc $(CFLAGS) $(LDFLAGS) -o $@ $(wildcard kernel/*.c)

# The xorriso options are the ones from Limine's USAGE.md.
# shortcut: boots as a CD only, run `limine bios-install` on the ISO if it ever has to start from a USB stick
rygan.iso: Makefile limine.conf build/rygan $(LIMINE)
	mkdir -p build/iso/boot/limine build/iso/EFI/BOOT
	cp build/rygan build/iso/boot/
	cp limine.conf build/iso/boot/limine/
	tar -xzf $(LIMINE) --strip-components=1 -C build/iso/boot/limine $(addprefix limine-binary/,limine-bios.sys limine-bios-cd.bin limine-uefi-cd.bin LICENSE)
	tar -xzf $(LIMINE) --strip-components=1 -C build/iso/EFI/BOOT limine-binary/BOOTX64.EFI
	xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table -hfsplus \
		-apm-block-size 2048 --efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		build/iso -o $@

run: rygan.iso
	qemu-system-x86_64 -m 512 -cdrom rygan.iso

# The kernel logs to the serial port, so the test reads there what it said.
test: rygan.iso
	log=$$(mktemp); \
	qemu-system-x86_64 -m 512 -cdrom rygan.iso -display none -serial file:$$log & \
	for i in $$(seq 60); do grep -q "Hello from RYGAN" $$log && break; sleep 0.5; done; \
	kill $$!; grep "Hello from RYGAN" $$log

clean:
	rm -rf build rygan.iso
