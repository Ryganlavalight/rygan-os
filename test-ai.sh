#!/bin/sh
# Talks to the AI and lets it write apps. Instead of Ollama, there's a small server here that gives the same kind of answers, so this
# doesn't say anything about how good an AI is.
. ./test-tools.sh
# With KEEP=folder, the pictures of its window go there.
truncate -s 128M "$log.disk"
site=$(mktemp -d)
cat > "$site/server.py" <<'END_OF_SERVER'
import http.server, json, sys, time, traceback
GOOD = '''#include <stdio.h>
#include <stdlib.h>
#include "rygan.h"

int main(void) {
    window("TITLE", 30, 8);
    for (;;) {
        char text[30];
        snprintf(text, sizeof text, "15%% of 80 is %.2f", 80 * 0.15);
        put_text(2, 2, text, WHITE, BLACK);
        wait_key();
    }
}
'''
CRASH = '''#include "rygan.h"
int main(void) {
    window("Crasher", 20, 5);
    if (WHEN)
        *(volatile int *)16 = 1;
}
'''
class Server(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *_): pass
    def start(self, status, kind):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
    def piece(self, data):
        self.wfile.write(b"%x\r\n%s\r\n" % (len(data), data))
        self.wfile.flush()
    def do_GET(self):
        assert self.path == "/api/tags", self.path
        self.start(200, "application/json; charset=utf-8")
        self.piece(json.dumps({"models": [{"name": n, "model": n, "size": 1, "details": {"family": "llama", "families": ["llama"]}}
                                          for n in ("small:1b", "big:7b", "gone:3b")]}).encode())
        self.piece(b"")
    def do_POST(self):
        asked = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        assert self.path == "/api/chat" and asked["stream"] is True and asked["think"] is False
        assert not self.headers.get("Origin") and not self.headers.get("Cookie")
        said = asked["messages"]
        assert said[0]["role"] == "system" and said[-1]["role"] == "user"
        last = said[-1]["content"]
        print("ASKED", asked["model"], len(said), json.dumps(last), flush=True)
        if asked["model"] == "gone:3b":
            self.start(404, "application/json; charset=utf-8")
            self.piece(json.dumps({"error": "model 'gone:3b' not found"}).encode())
            return self.piece(b"")
        good, title = GOOD, "Tips"
        if "blue" in last:
            assert "15%%" in last  # the program that it should change
            title = "Blue Tips"
        if "tip calculator" in last:
            good = GOOD.replace("80 * 0.15);", "80 * 0.15)")  # without the ; at first
        if "What went wrong: " in last:
            assert "crasher" in last or ("That's in line 9" in last and "15%%" in said[2]["content"]) or "'nothing'" in last, last
        good = CRASH.replace("WHEN", "wait_key()" if "What went" in last else "1") if "crasher" in last else good.replace("TITLE", title)
        if "never" in last or "'nothing'" in last:
            good = "int main(void) { return nothing; }\n"
        answer = "Here it is:\n```c\n" + good + "```\nHave fun!" if last.startswith(("make", "Change", "What went")) else \
            "It said \"" + last[:40] + "\" \\ and 2 < 3 & caf\u00e9 \U0001f600 is\tfine.\nSecond line" + " of many words" * 30
        self.start(200, "application/x-ndjson")
        for i in range(0, len(answer), 7):
            if "break off" in last and i > 40:
                return self.connection.close()
            if "slowly" in last:
                time.sleep(1)
            text = json.dumps({"model": asked["model"], "created_at": "2027-01-02T00:00:00Z", "message": {"role": "assistant", "content": answer[i:i + 7]}, "done": False},
                              ensure_ascii=i % 2 == 0, separators=(",", ":")).replace("<", "\\u003c") + "\n"
            data = text.encode()
            self.piece(data[:25])  # lines don't always come as a whole
            self.piece(data[25:])
        self.piece(b'{"model":"x","message":{"role":"assistant","content":""},"done_reason":"stop","done":true,"eval_count":9}\n')
        self.piece(b"")
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
print(server.server_port, flush=True)
server.handle_error = lambda *_: isinstance(sys.exc_info()[1], OSError) or traceback.print_exc()  # someone may click on Stop
server.serve_forever()
END_OF_SERVER
python3 "$site/server.py" > "$site/out" 2>&1 &
server=$!
trap 'kill $server; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$site/out" ]; do sleep 0.1; done
port=$(head -n 1 "$site/out")

# Waits until the server has got a question like this, so many times.
asked() {
    for i in $(seq 150); do
        [ "$(grep -c "^ASKED $2" "$site/out")" -ge "$1" ] && return
        sleep 0.2
    done
    echo "FAILED: the server wasn't asked \"$2\" $1 times" >&2
    return 1
}
look() {
    mouse 9 9 false && sleep 0.5 && echo "screendump $log.$1" && sleep 0.5 && { [ ! "$KEEP" ] || cp "$log.$1" "$KEEP/$1.ppm"; }
}
ai() {  # brings the window of the AI to the front
    press alt-6 && sleep 0.5
}
terminal() {
    press alt-1 && sleep 0.5
}

{
    saw 1 "^RYGAN restarts now\|is on the disk now" && saw 1 "^Network: on" && saw 1 "^Type help" && sleep 4 && app 1 &&
        line "ai" && saw 1 "^AI$" && sleep 1 && look start &&
        line "8.8.8.8" && sleep 2 && look far &&
        line "10.0.2.2:1" && sleep 2 && look nobody &&
        line "http://10.0.2.2:$port/" && sleep 2 && look there &&
        line "why is 2 < 3?" && asked 1 "small:1b 2 .why is 2 < 3?" && sleep 2 && look answer &&
        line "and what else" && asked 1 "small:1b 4 .and what else" && sleep 2 &&
        line "say it slowly" && asked 1 "small:1b 6" && sleep 3 && look slowly && click 388 119 && sleep 1 && look stopped &&
        line "please break off" && asked 1 "small:1b .*break off" && sleep 2 && look broken &&
        line "make me a simple tip calculator that looks nice" && asked 1 "small:1b 4 .What went wrong: " &&
        saw 1 "^Tips$" && sleep 1 && look tips && ai && look made &&
        line "make the text blue" && asked 1 "small:1b 2 .Change the program" && saw 1 "^Blue Tips$" && sleep 1 &&
        ai && line "make me a crasher" && asked 1 "small:1b 4 .What went wrong: crasher crashed" && saw 2 "^Crasher$" && sleep 1 && press x && saw 2 "^crasher crashed" && sleep 1 && look crashed && press esc && sleep 0.5 &&
        ai && line "explain" && asked 1 "small:1b .*Explain this error.*crasher crashed.*volatile" && sleep 2 && look explained &&
        line "make me a never working thing" && asked 4 "small:1b 4 .What went wrong: .*nothing" && sleep 3 && look never &&
        click 700 119 && sleep 2 && line "who are you" && asked 1 "big:7b .*who are you" && sleep 1 && click 700 119 && sleep 2 &&
        line "and you" && asked 1 "gone:3b .*and you" && sleep 1 && look gone && click 700 119 && sleep 2 &&
        terminal && line "write hello.c int main(void) { return 3 }" && line "compile hello.c" && saw 1 "type: ai explain" && sleep 0.5 &&
        line "stop ai" && line "ai explain" && saw 2 "^AI$" && asked 1 "small:1b 2 .*hello.c, line 1: .*return 3" && sleep 2 && look mistake &&
        line "q" && asked 1 "small:1b 4 .q" && sleep 2 && press esc && sleep 0.5 &&
        terminal && line "stop tip-calculator" && line "make me a tip calculator" && saw 2 "^Tips$" && sleep 1 &&
        terminal && line "files" && saw 1 " tip-calculator.c$" && saw 1 " tip-calculator-2.c$" && line "read tip-calculator-2.c" && saw 1 "80 \* 0.15);$" &&
        line "stop tip-calculator-2" && sleep 0.5 && line "stop ai" && sleep 0.5 && line "delete settings/ai" && line "remove ai" && saw 1 "^Removed" && line "ai" && line "make me a cake" && saw 1 "install ai$" &&
        line "shutdown" && sleep 3
    echo quit 2> /dev/null
} | vm -nic user,model=e1000

[ ! "$KEEP" ] || cp "$site/out" "$log" "$KEEP/"
if [ "$(tail -n 1 "$log")" != "> shutdown" ] || grep -q "Traceback\|Error" "$site/out"; then
    cat "$site/out"
    failed "The AI doesn't work."
fi
echo "RYGAN asks an AI, shows its answers, and turns the code that it writes into apps."
