# Runs wrong programs and compares what Ry says with mistakes.txt. In there, | is a new line, and => is in front of the message. With
# the word "write", it puts in what Ry says now.
import concurrent.futures, os, subprocess, sys, tempfile

HERE, COMPILER = os.path.dirname(os.path.abspath(__file__)), os.path.abspath("build/compiler")


def run(code):
    with tempfile.TemporaryDirectory() as folder:
        with open(f"{folder}/a.ry", "w") as file:
            file.write(code.replace("|", "\n"))
        made = subprocess.run([f"{COMPILER}/tcc", f"-B{COMPILER}", f"{COMPILER}/lib/start.o", "-static", "-o", "a", "a.ry"], cwd=folder,
                              capture_output=True, text=True, timeout=60)
        if made.returncode:
            return made.stderr.strip()
        os.chmod(f"{folder}/a", 0o755)
        return subprocess.run(["./a"], cwd=folder, capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL).stderr.strip()


with open(f"{HERE}/mistakes.txt") as file:
    lines = [line.rstrip("\n").split("  => ") for line in file]
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    answers = list(pool.map(run, (line[0] for line in lines)))
if sys.argv[1:] == ["write"]:
    with open(f"{HERE}/mistakes.txt", "w") as file:
        file.writelines(f"{line[0]}  => {answer}\n" for line, answer in zip(lines, answers))
wrong = [f"{line[0]}\n  has to say: {line[1]}\n  but says:   {answer}" for line, answer in zip(lines, answers) if len(line) > 1 and line[1] != answer]
sys.exit("FAILED: " + "\n".join(wrong) if wrong else 0)
