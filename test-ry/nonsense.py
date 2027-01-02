# Gives the compiler nonsense, made from the programs that are named behind this. It has to say what's wrong in one line, and must
# never crash or write C code that Tiny C doesn't understand. It only gets as much stack as it has on RYGAN.
import concurrent.futures, random, resource, subprocess, sys, tempfile

COMPILER = "build/compiler"
count, sources = int(sys.argv[1]), [open(name).read() for name in sys.argv[2:]]
PIECES = ["(", ")", "[", "]", "{", "}", '"', "end\n", "\n", "if ", "else ", "repeat ", "for each i in ", "for i from 1 to ", "function f(x)\n",
          "=", "==", "-", "not ", "is ", "in ", ",", "x", "1", "#", "\u201c", "\\", "say ", "add ", "remove item ", "to ", "return ", "\u00e9", "\x01",
          "..", "while ", "stop\n", "1.5.2", "key", "and "]
DEEP = ["(" * 60000, "say " + "[" * 50000, "say " + "-" * 50000 + "1", "say " + "not " * 9999 + "yes", "if yes\n" * 9999,
        "if yes\n" * 150 + "end\n" * 150, "say " + "1+" * 190 + "1", "say " + "1+" * 60000 + "1", "say " + "(" * 30 + "1" + ")" * 30,
        "x=[1]\nsay x" + "[1]" * 9999, 'say "' + '{"' * 9999, "say " + '"{' * 500 + "1" + '}"' * 500, "if no\n" + "else if no\n" * 3000 + "end",
        "say [" + "1," * 20000 + "1]", "x=" * 9999, "say " + "f(" * 9999, "repeat\n" * 190 + "stop\n" + "end\n" * 190,
        "\n".join(f"x{i} = {i}" for i in range(5000)), "say " + "9" * 5000, "say " + "x" * 60000, 'say "' + "a" * 60000 + '"',
        "function f(" + ",".join(f"a{i}" for i in range(300)) + ")\nend", "a[" * 20000, "a[1]" * 9000 + "=5", "say " + "1 and " * 3000 + "1"]


def change(text):
    if random.random() < 0.5:
        lines = text.split("\n")
        start = random.randrange(len(lines))
        text = "\n".join(lines[start:start + random.randrange(1, 12)])
    for _ in range(random.randrange(1, 6)):
        start = random.randrange(len(text) + 1)
        end = min(len(text), start + random.choice([0, 0, 1, 2, 5, 20]))
        text = text[:start] + (random.choice(PIECES) if random.random() < 0.8 else "") + text[end:]
    return text


def run(text):
    with tempfile.TemporaryDirectory() as folder:
        name = f"{folder}/a.ry"
        with open(name, "w") as file:
            file.write(text)
        made = subprocess.run([f"{COMPILER}/tcc", f"-B{COMPILER}", f"{COMPILER}/lib/start.o", "-static", "-Wall",
                               "-Werror=implicit-function-declaration", "-o", f"{folder}/a", name], capture_output=True, timeout=60,
                              preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_STACK, (1 << 20, 1 << 20)))
        said = made.stderr.decode("utf-8", "replace")
        fine = not said if not made.returncode else made.returncode == 1 and said.startswith(name + ":") and said.count("\n") == 1
        return None if fine else f"{text[:300]!r} ends with {made.returncode}: {said[-300:]}"


seed = random.randrange(1 << 32)
random.seed(seed)
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    wrong = [answer for answer in pool.map(run, DEEP + [change(random.choice(sources)) for _ in range(count)]) if answer]
sys.exit(f"FAILED with the random number {seed}: " + "\n".join(wrong[:5]) if wrong else 0)
