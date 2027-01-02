# Packs the code that others wrote into one file, with their licenses: python3 libraries.py musl.tar.gz libraries.tar
# RYGAN's list has room for 4,096 files, and these are more than 2,000. When RYGAN builds all of itself, compiler/build.c
# unpacks them in memory. The folder new/ is for what's done, and the headers don't need any work.
import glob
import io
import os
import sys
import tarfile

files = {}


def add(folder, place, *patterns):
    for pattern in patterns:
        found = glob.glob(os.path.join(place, pattern), recursive=True)
        assert found, f"{place}/{pattern} is missing"
        for path in found:
            if os.path.isfile(path):
                with open(path, "rb") as file:
                    files[f"{folder}/{os.path.relpath(path, place)}"] = file.read()


# musl has code for many processors. This takes what's for ours, and what Tiny C understands: it has no complex numbers, and
# its assembly inside of C code can't use the registers for fractions. For those functions, there's C code without any assembly.
# On the other hand, a file with nothing but assembly takes the place of the one with C code.
with tarfile.open(sys.argv[1]) as tar:
    for member in tar:
        top, *path = member.name.split("/")[1:] or [""]
        keep = {
            "COPYRIGHT": True,
            "include": True,
            "arch": path[0:1] in (["generic"], ["x86_64"]),
            "crt": path == ["crt1.c"] or path[0:1] == ["x86_64"],
            "src": path[0:1] != ["complex"] and (
                len(path) == 2 or path[0:1] == ["include"] or path[0:2] == ["malloc", "mallocng"]
                or path[1:2] == ["x86_64"] and path[-1].endswith(".s")),
        }.get(top)
        if keep and member.isfile():
            files["/".join(["musl", top, *path])] = tar.extractfile(member).read()
for name in list(files):
    if "/x86_64/" in name and name.startswith("musl/src/"):
        files.pop(name.replace("/x86_64/", "/")[:-1] + "c", None)
root = "musl/src/math/sqrtl.c"  # Tiny C can't calculate this one before the program runs
assert files[root].count(b"{.hi=three<<32,") == 1
files[root] = files[root].replace(b"{.hi=three<<32,", b"{.hi=0xc000000000000000,")
files["musl/obj/src/internal/version.h"] = b'#define VERSION "1.2.4"\n'
add("musl/obj/include", "build/compiler/include", "bits/alltypes.h", "bits/syscall.h")  # Ubuntu has made these two already

for name in "tcc libtcc tccpp tccgen tccdbg tccelf tccasm tccrun x86_64-gen x86_64-link i386-asm tcctools".split():
    add("tcc", "build/tcc", name + ".c")  # there is more, for other processors
add("tcc", "build/tcc", "*.h", "*.def", "COPYING", "lib/libtcc1.c", "lib/stdatomic.c", "lib/builtin.c", "lib/dsohandle.c",
    "lib/va_list.c", "lib/atomic.S", "lib/alloca.S")
add("bearssl", "build/bearssl", "LICENSE.txt", "inc/*.h", "src/**/*.[ch]")
add("quickjs", "build/engine", "LICENSE", "*.h", "quickjs.c", "libregexp.c", "libunicode.c", "cutils.c", "dtoa.c",
    "intl/*.[ch]", "temporal/*.[ch]")
add("webp", "build/webp", "COPYING", "src/dec/*.[ch]", "src/dsp/*.[ch]", "src/utils/*.[ch]", "src/webp/*.h", "src/enc/*.h")
add("brotli", "build/brotli", "LICENSE", "c/common/*.[ch]", "c/dec/*.[ch]", "c/include/**/*.h")
add("stb", "build", "stb_image.h")
add("songs", "build", "dr_*.h")
add("fonts", "build/fonts/usr/share/fonts/truetype/liberation", "*.ttf")
add("fonts", "build/fonts/usr/share/fonts/truetype/dejavu", "DejaVuSans.ttf")
add("fonts", "build/fonts/twemoji", "twemoji.woff2")
add("fonts/licenses", "build/fonts/usr/share/doc", "*/copyright")
add("fonts/licenses/twemoji", "build/fonts/twemoji", "LICENSE")
add("new/compiler/include", "build/compiler/include", "**/*.h")

with tarfile.open(sys.argv[2], "w", format=tarfile.USTAR_FORMAT) as tar:
    for name in sorted(files):
        entry = tarfile.TarInfo(name)
        entry.size = len(files[name])
        tar.addfile(entry, io.BytesIO(files[name]))
