# make        builds rygan.iso, the file to upload to Proxmox
# make run    boots it in a QEMU window, with disk.img as its disk
# make store  builds the website for the store in build/store
# make test   boots it without a window, uses its mouse and keyboard and checks the results
# make clean  removes everything that was built, but not the disk with your files

# The encryption for https. Nobody should write that on their own, so this is Thomas Pornin's library, BearSSL.
BEARSSL_SHA256 := 102a625bd8f6155260867a50c508df8d8c3f796985dd744df1a68e5cd1a79004
BEARSSL        := build/bearssl-0.6.tar.xz

LUA_VERSION := 5.4.7
LUA_SHA256  := 5c39111b3fc4c1c9e56671008955a1730f54a15b95e1f1bd0752b868b929d8e3
LUA         := build/lua-$(LUA_VERSION).tar.gz

# Pictures in web pages come as PNG, JPEG or GIF files. Sean Barrett's library reads them for the browser.
STB_SHA256 := dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020
STB        := build/stb_image.h

# The compiler that runs on RYGAN is Tiny C, which Fabrice Bellard began. This is the newest version from December 2026.
TCC_COMMIT := ec246b34fea6d0ff5851f954194a9cfa392067ce
TCC_SHA256 := 2ec0af349db3f884080e94e2a9819946ae5016bc423766a7d943394658a3af61
TCC        := build/tinycc.tar.gz

# The kernel has no C library (so the compiler mustn't replace loops with calls to one)
# and no floating point, and lives in the top 2 GiB.
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -fno-stack-protector -fcf-protection=none \
	-fno-tree-loop-distribute-patterns -fno-pic -mcmodel=kernel -mno-red-zone -mgeneral-regs-only
LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=0x1000

# Every .c file in programs/ is a program for the store. These ones are on the ISO, too.
PROGRAMS := build/programs/oops build/programs/snake build/programs/browser
STORE    := $(patsubst programs/%.c,%,$(wildcard programs/*.c)) lua

.PHONY: all run store test clean
.DELETE_ON_ERROR:

all: rygan.iso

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

$(STB):
	mkdir -p build
	curl -fL -o $@ https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image.h
	echo "$(STB_SHA256)  $@" | sha256sum -c -

# The browser is a standard program, too: RYGAN keeps it away from everything else, as nobody knows what's in a web page.
build/programs/browser: Makefile $(wildcard browser/*) $(wildcard programs/*.h) $(STB)
	mkdir -p build/programs
	musl-gcc -static -no-pie -O2 -s -Wall -Wextra -isystem build -o $@ $(wildcard browser/*.c)

$(TCC):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/TinyCC/tinycc/tar.gz/$(TCC_COMMIT)
	echo "$(TCC_SHA256)  $@" | sha256sum -c -

# The compiler with all that it needs, as it will be on RYGAN's disk: Tiny C, its own library, musl and what programs can ask
# RYGAN for. Tiny C builds its own library, and runs in build/ for that, because it looks for everything in the folder compiler.
build/compiler/tcc: Makefile $(TCC) compiler/start.c programs/rygan.h programs/ask.h programs/calls.h
	rm -rf build/tcc build/compiler
	mkdir -p build/tcc build/compiler/lib
	tar -xzf $(TCC) --strip-components=1 -C build/tcc
	cd build/tcc && ./configure --cc=musl-gcc --extra-cflags=-O2 --extra-ldflags="-static -no-pie -s" --config-musl --enable-static \
		--tccdir=compiler --sysincludepaths=compiler/include --libpaths=compiler/lib --crtprefix=compiler/lib --elfinterp=none
	$(MAKE) -C build/tcc tcc
	cp -r /usr/include/x86_64-linux-musl build/compiler/include
	cp build/tcc/include/*.h programs/rygan.h programs/ask.h programs/calls.h build/compiler/include/
	for name in crt1.o crti.o crtn.o libc.a libm.a; do cp /usr/lib/x86_64-linux-musl/$$name build/compiler/lib/ || exit; done
	musl-gcc -O2 -c -o build/compiler/lib/start.o compiler/start.c
	cp build/tcc/tcc $@
	cd build && for name in libtcc1.c stdatomic.c builtin.c dsohandle.c va_list.c atomic.S alloca.S; do \
	    compiler/tcc -Itcc -c -o tcc/lib/$$name.o tcc/lib/$$name || exit; done && compiler/tcc -ar compiler/lib/libtcc1.a tcc/lib/*.o

# What RYGAN copies from its CD to its disk when it needs that. The CD has it as a disk in RYGAN's own format.
build/files.img: files.py build/compiler/tcc
	python3 files.py $@ compiler=build/compiler

# The website for the store: all programs, and a list with what the first line of each one says about it.
store: $(addprefix build/programs/,$(STORE))
	mkdir -p build/store
	cp $^ programs/licenses.txt build/store/
	for name in $(STORE); do \
	    echo "$$(sha256sum < build/store/$$name | cut -c -64) $$name $$(head -n 1 programs/$$name.[ct]* | cut -c 4-)"; \
	done > build/store/list

# The bootloader, RYGAN and the programs are one file. The CD holds it as a floppy disk, because that's when the BIOS starts
# it like any other disk: with the first 512 bytes.
# shortcut: needs a classic BIOS, add a second bootloader if RYGAN ever has to start on a PC with UEFI
rygan.iso: Makefile $(wildcard bootloader/*) kernel/limine.h build/rygan $(PROGRAMS) build/files.img
	mkdir -p build/bootloader/cd
	strip -o build/bootloader/rygan build/rygan
	gcc $(CFLAGS) $(LDFLAGS) '-DPROGRAMS(X)=$(patsubst build/programs/%,X(%),$(PROGRAMS))' -T bootloader/boot.ld \
		-o build/bootloader/cd/floppy.img bootloader/boot.S bootloader/main.c
	truncate -s 1440K build/bootloader/cd/floppy.img
	cp build/bearssl/LICENSE.txt build/bootloader/cd/bearssl-license.txt
	cp browser/licenses.txt build/bootloader/cd/browser-licenses.txt
	cat compiler/licenses.txt build/tcc/COPYING > build/bootloader/cd/compiler-licenses.txt
	cp build/files.img build/bootloader/cd/files.img
	xorriso -as mkisofs -r -J -b floppy.img build/bootloader/cd -o $@

disk.img:
	truncate -s 64M $@

run: rygan.iso disk.img
	qemu-system-x86_64 -m 512 -cdrom rygan.iso -boot d -drive file=disk.img,format=raw -rtc base=localtime \
		-nic user,model=e1000,hostfwd=tcp:127.0.0.1:8080-:80

test: rygan.iso store
	sh test-network.sh & network=$$!; sh test-files.sh & files=$$!; sh test-programs.sh & programs=$$!; \
	    sh test-browser.sh & browser=$$!; sh test-compiler.sh & compiler=$$!; sh test.sh; desktop=$$?; \
	    wait $$network && wait $$files && wait $$programs && wait $$browser && wait $$compiler && exit $$desktop

clean:
	rm -rf build rygan.iso
