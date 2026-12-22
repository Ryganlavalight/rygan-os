# make        builds rygan.iso, the file to upload to Proxmox
# make run    boots it in a QEMU window
# make clean  removes everything that was built

LIMINE_VERSION := 12.12.0
LIMINE_SHA256  := c79f417dbda8f431c6907f1306da83205fe4200130d7d5011786d290e860ff40
LIMINE         := build/limine-$(LIMINE_VERSION).tar.gz

.PHONY: all run clean
.DELETE_ON_ERROR:

all: rygan.iso

$(LIMINE):
	mkdir -p build
	curl -fL -o $@ https://github.com/limine-bootloader/limine/releases/download/v$(LIMINE_VERSION)/limine-binary.tar.gz
	echo "$(LIMINE_SHA256)  $@" | sha256sum -c -

# The xorriso options are the ones from Limine's USAGE.md.
# shortcut: boots as a CD only, run `limine bios-install` on the ISO if it ever has to start from a USB stick
rygan.iso: Makefile limine.conf $(LIMINE)
	rm -rf build/iso
	mkdir -p build/iso/boot/limine build/iso/EFI/BOOT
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

clean:
	rm -rf build rygan.iso
