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

NANO_VERSION := 7.2
NANO_SHA256  := 86f3442768bd2873cec693f83cdf80b4b444ad3cc14760b74361474fc87a4526
NANO         := build/nano-$(NANO_VERSION).tar.xz

NCURSES_SHA256 := 37a12a0f8ae2605012c9a164dd286b0cfa02b51b5055836d09eb3d597fc351b1
NCURSES        := build/ncurses-6.4.tar.gz

# Doom: the game as doomgeneric has it, which is easy to bring to other systems, Chocolate Doom for the music, and Freedoom's levels.
# Those that came with the game aren't free, but everyone may pass these on.
DOOM_COMMIT      := e257a09527062bfb986b6e5e0780839b6cbd5b71
DOOM_SHA256      := 26f8f60daa6c6e4d3c01e5eac9fb700d592dede803d13ac848154ff356b2a2e7
DOOM             := build/doomgeneric.tar.gz
CHOCOLATE_SHA256 := f923dfd6415dd8b5167d5d75567ee010fbdd7368541a23d1022e8e3cf09047d6
CHOCOLATE        := build/chocolate-doom.tar.gz
FREEDOOM_SHA256  := b7dd84233d088c2089f06764f2546ca68d663054799cc0df97ac1195eafa77ae
FREEDOOM         := build/freedoom-0.13.0.deb

# Pictures in web pages come as PNG, JPEG or GIF files, which Sean Barrett's library reads for the browser, or as WebP files.
# Those are Google's, and so is the library for them.
STB_SHA256  := dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020
STB         := build/stb_image.h
WEBP_SHA256 := 7d6fab70cf844bf6769077bd5d7a74893f8ffd4dfb42861745750c63c2a5c92c
WEBP        := build/libwebp-1.5.0.tar.gz

# The player reads songs with David Reid's libraries.
SONGS_COMMIT := d5aaf98f84c574add55e5996fa5348f326feceee
MP3_SHA256   := ad4d9274f7a49438950924b9592140028f76d3bcddd72ec1625349d78549f963
FLAC_SHA256  := 63ad404f8ef7b46effd0ad467d3838252a5de5e777a823ecc6b779da11794183
WAV_SHA256   := 1c77b5fb4c033fc55f5c08183be63df3ccdcb03b11fc9f2b409cbd415a2da4a4
SONGS        := build/dr_mp3.h build/dr_flac.h build/dr_wav.h

# The fonts of web pages are packed with Brotli, which is Google's, too.
BROTLI_SHA256 := 10973f4b4199eafa1d5735ef661ddb2ec2f97319ee9fd1824d4aabe08cff5265
BROTLI        := build/brotli-1.1.0.tar.gz

# The browser's fonts: Liberation, which has letters as wide as those of Arial, Times and Courier, and DejaVu for the symbols.
LIBERATION_SHA256 := 065c2ab1abc9108b17d401016dc594b79750904390f095845c93bb06e1153acc
LIBERATION        := build/fonts-liberation-2.1.5.deb
DEJAVU_SHA256     := 40049660c194f3b8a2541fc7369efebb10e9f94bdac836a2f38fafedd10fa73a
DEJAVU            := build/fonts-dejavu-2.37.deb
FONTS             := build/fonts/usr/share/fonts/truetype
# And for the emojis: Twemoji, which Twitter gave to everyone.
EMOJIS_SHA256     := 10cb935907d7dc3d46e254d6ff54b3e042652eb08f6973c81cd2c4225e6ebac5
EMOJIS            := build/twemoji-colr-font-15.0.3.tgz

# The compiler that runs on RYGAN is Tiny C, which Fabrice Bellard began. This is the newest version from December 2026.
TCC_COMMIT := ec246b34fea6d0ff5851f954194a9cfa392067ce
TCC_SHA256 := 2ec0af349db3f884080e94e2a9819946ae5016bc423766a7d943394658a3af61
TCC        := build/tinycc.tar.gz

# The C library of most programs. It comes ready-made with Ubuntu's musl-tools, and this is its code, for when RYGAN builds all
# of itself.
MUSL_SHA256 := 7a35eae33d5372a7c0da1188de798726f68825513b7ae3ebe97aaaa52114f039
MUSL        := build/musl-1.2.4.tar.gz

# What the Linux window starts with: the folder linux of a small Linux, with BusyBox and the store apk.
ALPINE_VERSION := 3.25.1
ALPINE_SHA256  := b1382140c8e6c1b83d2aa7a1e2f1ea96d049110e9e75f79ea64af63ec0fa5a53
ALPINE         := build/alpine-minirootfs-$(ALPINE_VERSION)-x86_64.tar.gz

# The kernel has no C library (so the compiler mustn't replace loops with calls to one)
# and no floating point, and lives in the top 2 GiB.
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -fno-stack-protector -fcf-protection=none \
	-fno-tree-loop-distribute-patterns -fno-pic -mcmodel=kernel -mno-red-zone -mgeneral-regs-only
LDFLAGS := -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=0x1000

# Every .c file in programs/ is a program for the store. These ones are on the ISO, too.
PROGRAMS := build/programs/oops build/programs/snake build/programs/ai
VERSION  := $(shell sed -n 's/^\#define VERSION "\(.*\)"$$/\1/p' kernel/kernel.h)
STORE    := $(patsubst programs/%.c,%,$(wildcard programs/*.c)) lua python adventure nano doom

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

build/rygan: Makefile $(wildcard kernel/*) $(wildcard programs/*.h) build/bearssl/bearssl.a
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

$(NANO):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/n/nano/nano_$(NANO_VERSION).orig.tar.xz
	echo "$(NANO_SHA256)  $@" | sha256sum -c -

$(NCURSES):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/n/ncurses/ncurses_6.4%2b20240113.orig.tar.gz
	echo "$(NCURSES_SHA256)  $@" | sha256sum -c -

# nano draws with the library ncurses, which has the codes of all kinds of terminals. RYGAN's windows are like Linux's console, so
# it only gets those. vt.h is a header of Linux's own that musl doesn't have.
build/programs/nano: Makefile $(NANO) $(NCURSES)
	rm -rf build/nano build/ncurses
	mkdir -p build/programs build/nano build/ncurses/out/include/linux
	tar -xJf $(NANO) --strip-components=1 -C build/nano
	tar -xzf $(NCURSES) --strip-components=1 -C build/ncurses
	cp /usr/include/linux/vt.h build/ncurses/out/include/linux/
	cd build/ncurses && ./configure -q --prefix=$(CURDIR)/build/ncurses/out --enable-widec --with-fallbacks=linux --disable-database \
		$(addprefix --without-,ada cxx cxx-binding debug manpages progs tests) CC=musl-gcc && \
		$(MAKE) -s libs && $(MAKE) -s install.libs install.includes
	cd build/nano && ./configure -q --disable-libmagic --disable-nls --enable-utf8 CC=musl-gcc LDFLAGS="-static -no-pie -s" \
		CPPFLAGS="-I$(CURDIR)/build/ncurses/out/include -I$(CURDIR)/build/ncurses/out/include/ncursesw" \
		NCURSESW_LIBS="-L$(CURDIR)/build/ncurses/out/lib -lncursesw" && $(MAKE) -s
	cp build/nano/src/nano $@

$(DOOM):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/ozkl/doomgeneric/tar.gz/$(DOOM_COMMIT)
	echo "$(DOOM_SHA256)  $@" | sha256sum -c -

$(CHOCOLATE):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/universe/c/chocolate-doom/chocolate-doom_3.0.1%2breally3.0.0%2bgit1548.orig.tar.gz
	echo "$(CHOCOLATE_SHA256)  $@" | sha256sum -c -

$(FREEDOOM):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/universe/f/freedoom/freedoom_0.13.0-1_all.deb
	echo "$(FREEDOOM_SHA256)  $@" | sha256sum -c -

# doom.c and the headers next to it have what's different on RYGAN, so the code of others stays as it is. Only m_config.c gets its old
# code back, which keeps the settings. The parts that doomgeneric has for other systems stay out.
DOOM_CC := musl-gcc -O2 -w -c -D_DEFAULT_SOURCE -DNORMALUNIX -DLINUX -DFEATURE_SOUND -DDG_music_module=music_opl_module \
	-DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I../doomgeneric -I../../../doom -I../chocolate -I../../../programs
build/programs/doom: Makefile $(DOOM) $(CHOCOLATE) $(FREEDOOM) $(wildcard doom/*) $(wildcard programs/*.h)
	mkdir -p build/programs build/doom/chocolate build/doom/levels build/doom/objects
	tar -xzf $(DOOM) --strip-components=1 -C build/doom
	tar -xzf $(CHOCOLATE) --strip-components=2 -C build/doom/chocolate --wildcards '*/opl/opl*' '*/src/midifile.*' '*/src/i_oplmusic.c'
	dpkg-deb -x $(FREEDOOM) build/doom/levels
	cd build/doom/objects && \
	    ls ../doomgeneric/*.c | grep -v '/doomgeneric_\|/w_file_stdc\|/i_sdl\|/i_allegro\|/gusconf\|/m_config' | xargs -P 4 -n 8 $(DOOM_CC) && \
	    sed 's/^#if ORIGCODE/#if 1/' ../doomgeneric/m_config.c > m_config.c && $(DOOM_CC) m_config.c && \
	    $(DOOM_CC) -include music.h $(patsubst %,../chocolate/%.c,opl opl3 opl_queue opl_sdl midifile i_oplmusic) && \
	    $(DOOM_CC) -Wall -Wextra -Wa,-I../levels/usr/share/games/doom ../../../doom/doom.c ../../../doom/levels.S
	musl-gcc -static -no-pie -s -Wl,--wrap=M_FileExists,--wrap=M_SetConfigDir -o $@ build/doom/objects/*.o -lm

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

# This one is ours, but it needs files, so it has the C library.
build/programs/guestbook: Makefile programs/guestbook.c
	mkdir -p build/programs
	musl-gcc -static -no-pie -O2 -s -Wall -Wextra -o $@ programs/guestbook.c

$(STB):
	mkdir -p build
	curl -fL -o $@ https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image.h
	echo "$(STB_SHA256)  $@" | sha256sum -c -

$(WEBP):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/libw/libwebp/libwebp_1.5.0.orig.tar.gz
	echo "$(WEBP_SHA256)  $@" | sha256sum -c -

build/webp/webp.a: Makefile $(WEBP)
	rm -rf build/webp
	mkdir -p build/webp/objects
	tar -xzf $(WEBP) --strip-components=1 -C build/webp
	cd build/webp/objects && find ../src/dec ../src/dsp ../src/utils -name '*.c' | xargs -P 4 -n 8 musl-gcc -O2 -I.. -c
	ar rcs $@ build/webp/objects/*.o

$(BROTLI):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/b/brotli/brotli_1.1.0.orig.tar.gz
	echo "$(BROTLI_SHA256)  $@" | sha256sum -c -

build/brotli/brotli.a: Makefile $(BROTLI)
	rm -rf build/brotli
	mkdir -p build/brotli/objects
	tar -xzf $(BROTLI) --strip-components=1 -C build/brotli
	cd build/brotli/objects && musl-gcc -O2 -I../c/include -c ../c/common/*.c ../c/dec/*.c
	ar rcs $@ build/brotli/objects/*.o

$(LIBERATION):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/f/fonts-liberation/fonts-liberation_2.1.5-3_all.deb
	echo "$(LIBERATION_SHA256)  $@" | sha256sum -c -

$(DEJAVU):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/main/f/fonts-dejavu/fonts-dejavu-core_2.37-8_all.deb
	echo "$(DEJAVU_SHA256)  $@" | sha256sum -c -

$(EMOJIS):
	mkdir -p build
	curl -fL -o $@ https://registry.npmjs.org/twemoji-colr-font/-/$(notdir $@)
	echo "$(EMOJIS_SHA256)  $@" | sha256sum -c -

# What runs the scripts of web pages: QuickJS, with what the browser needs from inside of it. Pages can also ask for the time zone
# EST, and not only for names like America/New_York, so it has to look for them in its list.
build/engine/engine.a: Makefile $(QUICKJS) browser/engine.c browser/engine.h
	rm -rf build/engine
	mkdir -p build/engine/objects
	tar -xzf $(QUICKJS) --strip-components=1 -C build/engine
	sed -i 's/^    return has_slash;$$/    return ti_tz_can_be_named(str);/' build/engine/intl/datetimeformat.c
	cd build/engine/objects && ls ../../../browser/engine.c ../libregexp.c ../libunicode.c ../cutils.c ../dtoa.c ../intl/*.c ../temporal/*.c | \
		xargs -P 4 -n 1 musl-gcc -O2 -w -D_GNU_SOURCE '-DCONFIG_VERSION="$(QUICKJS_VERSION)"' -DCONFIG_TEMPORAL_INTL -isystem .. -c
	ar rcs $@ build/engine/objects/*.o

# The browser is a standard program, too: RYGAN keeps it away from everything else, as nobody knows what's in a web page.
build/browser/cd/browser: Makefile $(wildcard browser/* browser/js/*) $(wildcard programs/*.h) $(STB) build/webp/webp.a build/brotli/brotli.a build/engine/engine.a build/bearssl/bearssl.a $(LIBERATION) $(DEJAVU) $(EMOJIS)
	rm -rf build/browser build/fonts
	mkdir -p build/browser/cd build/browser/objects
	dpkg-deb -x $(LIBERATION) build/fonts
	dpkg-deb -x $(DEJAVU) build/fonts
	mkdir -p build/fonts/twemoji
	tar -xzf $(EMOJIS) --strip-components=1 -C build/fonts/twemoji
	cd build/browser/objects && printf '%s\n' $(addprefix ../../../,$(filter-out browser/engine.c,$(wildcard browser/*.c)) browser/files.S) | xargs -P 4 -n 1 \
		musl-gcc -O2 -Wall -Wextra -isystem ../.. -isystem ../../webp/src -isystem ../../brotli/c/include -isystem ../../engine -isystem ../../bearssl/inc -Wa,-I../../../browser \
		-Wa,-I../../../$(FONTS)/liberation -Wa,-I../../../$(FONTS)/dejavu -Wa,-I../../../build/fonts/twemoji -c
	musl-gcc -static -no-pie -s -o $@ build/browser/objects/*.o build/webp/webp.a build/brotli/brotli.a build/engine/engine.a build/bearssl/bearssl.a -lm

$(SONGS):
	mkdir -p build
	curl -fL -o $@ https://raw.githubusercontent.com/mackron/dr_libs/$(SONGS_COMMIT)/$(notdir $@)
	echo "$($(if $(findstring mp3,$@),MP3,$(if $(findstring flac,$@),FLAC,WAV))_SHA256)  $@" | sha256sum -c -

# Another standard program that comes with RYGAN. The Files app starts it for songs.
build/player/player: Makefile player/player.c $(wildcard programs/*.h) $(SONGS)
	mkdir -p build/player
	musl-gcc -O2 -Wall -Wextra -static -no-pie -s -isystem build -isystem programs -o $@ player/player.c -lm

$(TCC):
	mkdir -p build
	curl -fL -o $@ https://codeload.github.com/TinyCC/tinycc/tar.gz/$(TCC_COMMIT)
	echo "$(TCC_SHA256)  $@" | sha256sum -c -

# The compiler with all that it needs, as it will be on RYGAN's disk: Tiny C, its own library, musl and what programs can ask
# RYGAN for. If nobody tells Tiny C where that is, it takes the folder compiler, so it runs in build/ to build its own library.
# The patch makes it name the line where something is missing, and not the next one that has code in it. It also lets Tiny C
# build the bootloader. compiler/build.c makes Tiny C one program with what builds all of RYGAN.
# For RYGAN's own kernel, there's also the encryption.
PROGRAM_HEADERS := $(addprefix programs/,rygan.h ask.h calls.h colors.h ry.h)
build/compiler/tcc: Makefile $(TCC) $(wildcard compiler/*) $(PROGRAM_HEADERS) build/bearssl/bearssl.a
	rm -rf build/tcc build/compiler
	mkdir -p build/tcc build/compiler/lib
	tar -xzf $(TCC) --strip-components=1 -C build/tcc
	patch -d build/tcc -p1 < compiler/tcc.patch
	cd build/tcc && gcc -DC2STR -o c2str conftest.c && ./c2str include/tccdefs.h tccdefs_.h
	musl-gcc -O2 -static -no-pie -s -isystem build/tcc -Icompiler -o build/tcc/tcc compiler/build.c compiler/ry.c
	cp -r /usr/include/x86_64-linux-musl build/compiler/include
	cp build/tcc/include/*.h $(PROGRAM_HEADERS) build/bearssl/inc/*.h build/compiler/include/
	strip --strip-debug -o build/compiler/lib/bearssl.a build/bearssl/bearssl.a
	for name in crt1.o crti.o crtn.o libc.a libm.a; do cp /usr/lib/x86_64-linux-musl/$$name build/compiler/lib/ || exit; done
	musl-gcc -O2 -c -o build/compiler/lib/start.o compiler/start.c
	cp build/tcc/tcc $@
	cd build && for name in libtcc1.c stdatomic.c builtin.c dsohandle.c va_list.c atomic.S alloca.S; do \
	    compiler/tcc -Itcc -c -o tcc/lib/$$name.o tcc/lib/$$name || exit; done && compiler/tcc -ar compiler/lib/libtcc1.a tcc/lib/*.o

# The bootloader, RYGAN and the programs are one file. There are two of them, because the first 512 bytes for the CD (cd.S) and
# for RYGAN's own disk (disk.S) aren't the same. The CD holds the first one as a floppy disk, because that's when the BIOS starts
# it like any other disk: with the first 512 bytes. A PC with UEFI starts a program from another floppy disk on the CD, which
# gets RYGAN from wherever it is. On a USB stick, that one is a part of the disk of its own, and stick.S has the list of those.
START := gcc $(CFLAGS) $(LDFLAGS) '-DPROGRAMS(X)=$(patsubst build/programs/%,X(%),$(PROGRAMS))' -Wa,-Ibuild/programs -Wa,-Ibuild/bootloader
build/bootloader/disk/start: Makefile $(wildcard bootloader/*) kernel/limine.h kernel/cd.h build/rygan $(PROGRAMS)
	rm -rf build/bootloader
	mkdir -p build/bootloader/cd build/bootloader/disk
	strip -o build/bootloader/rygan build/rygan
	for place in cd disk; do \
	    $(START) -T bootloader/boot.ld -o build/bootloader/$$place/start \
	        bootloader/$$place.S bootloader/boot.S bootloader/main.c || exit; done
	truncate -s 1440K build/bootloader/cd/start
	$(START) -fpie -mcmodel=small -T bootloader/efi.ld -o build/bootloader/boot.efi bootloader/efi.S bootloader/efi.c
	$(START) -Wl,-Ttext=0,--oformat=binary -o build/bootloader/efi.img bootloader/fat.S
	$(START) -Wl,-Ttext=0x7c00,--oformat=binary -o build/bootloader/stick bootloader/stick.S

$(MUSL):
	mkdir -p build
	curl -fL -o $@ http://archive.ubuntu.com/ubuntu/pool/universe/m/musl/musl_1.2.4.orig.tar.gz
	echo "$(MUSL_SHA256)  $@" | sha256sum -c -

build/libraries/libraries.tar: libraries.py $(MUSL) build/compiler/tcc build/browser/cd/browser $(SONGS)
	mkdir -p build/libraries
	python3 libraries.py $(MUSL) $@

$(ALPINE):
	mkdir -p build
	curl -fL -o $@ https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/x86_64/$(notdir $@)
	echo "$(ALPINE_SHA256)  $@" | sha256sum -c -

# It's unpacked already, because the kernel doesn't know how to do that.
build/linux/linux.tar: $(ALPINE)
	mkdir -p build/linux
	gunzip -c $(ALPINE) > $@

# A folder with all of this version, which RYGAN copies to its disk: how it starts, the browser, the compiler, its own code,
# the code that others wrote, and Linux. The CD has it as a disk in RYGAN's own format.
build/files.img: files.py build/bootloader/disk/start build/compiler/tcc build/browser/cd/browser build/player/player build/libraries/libraries.tar build/linux/linux.tar
	rm -rf build/headers
	mkdir build/headers
	cp $(PROGRAM_HEADERS) programs/address.h $(patsubst build/%,%.c,$(PROGRAMS)) build/headers/
	python3 files.py $@ rygan/$(VERSION)/compiler=build/compiler rygan/$(VERSION)=build/browser/cd \
		rygan/$(VERSION)=build/player rygan/$(VERSION)=build/bootloader/disk rygan/$(VERSION)=build/libraries rygan/$(VERSION)=build/linux \
		rygan/$(VERSION)/code/programs=build/headers $(foreach part,kernel bootloader browser player compiler,rygan/$(VERSION)/code/$(part)=$(part))

# The website for the store: all programs, and a list with what the first line of each one says about it. RYGAN itself is there, too.
store: $(addprefix build/programs/,$(STORE)) rygan.iso
	rm -rf build/store
	mkdir -p build/store
	cp $(filter-out rygan.iso,$^) programs/licenses.txt build/store/
	cp build/nano/COPYING build/store/gpl.txt
	cp rygan.iso build/store/rygan-$(VERSION).iso
	echo "$$(sha256sum < rygan.iso | cut -c -64) $(VERSION) $$(sed -n 's/^#define WHATS_NEW "\(.*\)".*/\1/p' kernel/kernel.h)" > build/store/rygan
	for name in $(STORE); do \
	    echo "$$(sha256sum < build/store/$$name | cut -c -64) $$name $$(head -n 1 programs/$$name.[ct]* | cut -c 4-)"; \
	done > build/store/list

rygan.iso: build/files.img
	cp build/bearssl/LICENSE.txt build/bootloader/cd/bearssl-license.txt
	cat browser/licenses.txt build/engine/LICENSE build/webp/COPYING build/brotli/LICENSE build/fonts/twemoji/LICENSE build/fonts/usr/share/doc/*/copyright > build/bootloader/cd/browser-licenses.txt
	sed -n '/^This software is available as a choice/,$$p' build/dr_mp3.h | cat player/licenses.txt - > build/bootloader/cd/player-licenses.txt
	cat compiler/licenses.txt build/tcc/COPYING > build/bootloader/cd/compiler-licenses.txt
	cat programs/linux-licenses.txt /usr/share/common-licenses/GPL-2 > build/bootloader/cd/linux-licenses.txt
	cp build/files.img build/bootloader/cd/files.img
	xorriso -as mkisofs -r -J -V RYGAN -G build/bootloader/stick -append_partition 1 0xef build/bootloader/efi.img \
		-b start -eltorito-alt-boot -e --interval:appended_partition_1:all:: -no-emul-boot build/bootloader/cd -o $@

# The disk comes before the CD, so a version that came over the internet starts here, too. In Ubuntu on Windows, the sound goes to a
# server that Windows has, and its address is in PULSE_SERVER. Everywhere else, QEMU finds the way on its own.
comma := ,
SOUND := $(if $(PULSE_SERVER),-audiodev pa$(comma)id=sound$(comma)server=$(PULSE_SERVER) -device hda-output$(comma)audiodev=sound,-device hda-output)
run: rygan.iso
	truncate -s '>256M' disk.img
	qemu-system-x86_64 -m 512 -cdrom rygan.iso -boot order=cd -drive file=disk.img,format=raw \
		-nic user,model=e1000,hostfwd=tcp:127.0.0.1:8080-:80 -device intel-hda $(SOUND)

test: rygan.iso store
	for test in $(filter-out test-tools.sh,$(wildcard test*.sh)); do sh $$test & all="$$all $$!"; done; \
	    for test in $$all; do wait $$test || failed=1; done; [ ! "$$failed" ]

clean:
	rm -rf build rygan.iso
