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

QUICKJS_VERSION := 2026-06-04
QUICKJS_COMMIT  := a62efe500e6c9c59db8448b1c2976c25c8c95316
QUICKJS_SHA256  := e2dc4aa50a6593391257e6c9da68404a6e6afe46dda9db7e363fe54101aabbc8
QUICKJS         := build/quickjs-$(QUICKJS_VERSION).tar.gz

PYTHON_VERSION := 1.29.0
PYTHON_SHA256  := 8072f6ad42c0e3bbfca88ed09bf8f1106ce207a39129af920f70081b8f2fe286
PYTHON         := build/micropython-$(PYTHON_VERSION).tar.gz

ADVENTURE_VERSION := 1.22
ADVENTURE_SHA256  := a40127c8296a5872ff69b53ecf4028797999f87cbc0735b9c379cecd1cb446f7
ADVENTURE         := build/open-adventure-$(ADVENTURE_VERSION).tar.gz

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
STORE    := $(patsubst programs/%.c,%,$(wildcard programs/*.c)) lua python adventure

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

$(PYTHON):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/micropython/micropython/tar.gz/refs/tags/v$(PYTHON_VERSION)
	echo "$(PYTHON_SHA256)  $@" | sha256sum -c -

# Without the parts for the network, for threads and for keys that move the cursor. It would take its version from our own
# repository. With that and the date, every build is the same.
build/programs/python: Makefile $(PYTHON)
	mkdir -p build/programs build/python
	tar -xzf $(PYTHON) --strip-components=1 -C build/python
	MICROPY_GIT_TAG=v$(PYTHON_VERSION) SOURCE_DATE_EPOCH=1785542400 $(MAKE) -s -C build/python/ports/unix CC=musl-gcc LDFLAGS_EXTRA="-static -no-pie" \
		FROZEN_MANIFEST= MICROPY_USE_READLINE=0 $(foreach part,PY_BTREE PY_FFI PY_SOCKET PY_SSL PY_TERMIOS PY_THREAD VFS_FAT \
		VFS_LFS1 VFS_LFS2,MICROPY_$(part)=0)
	cp build/python/ports/unix/build-standard/micropython $@

$(ADVENTURE):
	mkdir -p build
	curl -fL -o $@ https://gitlab.com/esr/open-adventure/-/archive/$(ADVENTURE_VERSION)/open-adventure-$(ADVENTURE_VERSION).tar.gz
	echo "$(ADVENTURE_SHA256)  $@" | sha256sum -c -

build/programs/adventure: Makefile $(ADVENTURE) programs/readline.h
	mkdir -p build/programs build/adventure/editline
	tar -xzf $(ADVENTURE) --strip-components=1 -C build/adventure
	cp programs/readline.h build/adventure/editline/
	cd build/adventure && python3 make_dungeon.py && musl-gcc -static -no-pie -O2 -s -w -std=c99 -D_DEFAULT_SOURCE \
		-DADVENT_AUTOSAVE '-DVERSION="$(ADVENTURE_VERSION)"' -I. -o ../programs/adventure \
		main.c init.c actions.c score.c misc.c saveresume.c dungeon.c

$(QUICKJS):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/bellard/quickjs/tar.gz/$(QUICKJS_COMMIT)
	echo "$(QUICKJS_SHA256)  $@" | sha256sum -c -

# Our own js.c lets you type JavaScript, and QuickJS runs it.
build/programs/js: Makefile $(QUICKJS) programs/js.c
	mkdir -p build/programs build/quickjs
	tar -xzf $(QUICKJS) --strip-components=1 -C build/quickjs
	musl-gcc -static -no-pie -O2 -s -D_GNU_SOURCE '-DCONFIG_VERSION="$(QUICKJS_VERSION)"' -isystem build/quickjs -o $@ \
		programs/js.c $(patsubst %,build/quickjs/%.c,quickjs quickjs-libc libregexp libunicode cutils dtoa) -lm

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
# The patch makes it name the line where something is missing, and not the next one that has code in it.
build/compiler/tcc: Makefile $(TCC) compiler/start.c compiler/tcc.patch programs/rygan.h programs/ask.h programs/calls.h
	rm -rf build/tcc build/compiler
	mkdir -p build/tcc build/compiler/lib
	tar -xzf $(TCC) --strip-components=1 -C build/tcc
	patch -d build/tcc -p1 < compiler/tcc.patch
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
	qemu-system-x86_64 -m 512 -cdrom rygan.iso -boot d -drive file=disk.img,format=raw \
		-nic user,model=e1000,hostfwd=tcp:127.0.0.1:8080-:80

test: rygan.iso store
	for test in $(filter-out test-tools.sh,$(wildcard test*.sh)); do sh $$test & all="$$all $$!"; done; \
	    for test in $$all; do wait $$test || failed=1; done; [ ! "$$failed" ]

clean:
	rm -rf build rygan.iso
