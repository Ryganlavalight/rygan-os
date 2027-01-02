#!/bin/sh
# Gets programs from Alpine Linux's store in the Linux window: htop shows what's running, ssh logs in to this PC, git gets a
# project, and a Python program uses a package from pip. This PC passes on what it gets from the internet, so it needs that.
. ./test-tools.sh
site=$(mktemp -d)
git init -q "$site/work" && echo 'import requests; print("requests", requests.get(__import__("sys").argv[1]).text)' > "$site/work/ask.py"
git -C "$site/work" add . && git -C "$site/work" -c user.name=test -c user.email=test@localhost commit -qm first &&
    git clone -q --bare "$site/work" "$site/project.git" && git -C "$site/project.git" update-server-info
echo "hello from your PC" > "$site/hello"
ssh-keygen -q -t ed25519 -N "" -f "$site/key" && ssh-keygen -q -t ed25519 -N "" -f "$site/host" && cp "$site/key.pub" "$site/allowed"
port=$((20000 + $$ % 10000))
python3 -c '
import functools, http.server, os, sys, urllib.request
class Relay(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        kind, _, path = self.path[1:].partition("/")
        start = {"alpine": "https://dl-cdn.alpinelinux.org/alpine/", "pypi": "https://pypi.org/", "files": "https://files.pythonhosted.org/"}.get(kind)
        if not start:
            return super().do_GET()
        try:
            data = urllib.request.urlopen(start + path, timeout=60).read()
        except OSError:
            return self.send_error(404)
        if kind == "pypi":
            data = data.replace(b"https://files.pythonhosted.org/", b"/files/")
        self.send_response(200)
        self.send_header("Content-Type", "text/html" if kind == "pypi" else "application/octet-stream")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Relay, directory=sys.argv[1]))
print(server.server_port, flush=True)
server.serve_forever()' "$site" > "$log.1" 2> /dev/null &
server=$!
[ "$(id -u)" != 0 ] || mkdir -p /run/sshd
$(command -v sshd || echo /usr/sbin/sshd) -D -p $port -h "$site/host" -o ListenAddress=127.0.0.1 -o AuthorizedKeysFile="$site/allowed" -o StrictModes=no \
    -o PermitRootLogin=yes -o PidFile=none 2> /dev/null &
ssh=$!
trap 'kill $server $ssh; rm -rf "$site" "$log" "$log".*' EXIT
while [ ! -s "$log.1" ]; do sleep 0.1; done
address="http://10.0.2.2:$(cat "$log.1")"
cat > "$site/set" <<END
sed -i "s#https://cdn.alpinelinux.org#$address/alpine#" /etc/apk/repositories
export PIP_INDEX_URL=$address/pypi/simple PIP_TRUSTED_HOST=10.0.2.2
wget -q $address/key; chmod 600 key
END
truncate -s 400M "$log.disk"

{
    saw 1 "^Network: on" && saw 1 "^Type help" && sleep 2 && app 7 && saw 1 "^window, type exit" && sleep 1 &&
        line "wget -q $address/set; . ./set" && sleep 2 &&
        line "apk add htop" && saw 1 "^OK: .* packages" 60 && line "htop" && sleep 4 && echo "screendump $log.2" && sleep 0.5 && press f10 && sleep 1 &&
        line "ssh -i key -o StrictHostKeyChecking=no -p $port $(id -un)@10.0.2.2" && saw 1 "Getting ssh" && sleep 15 &&
        line 'echo "logged in, $(stty size)"' && saw 1 "^logged in, 25 80" && line "exit" && saw 1 "^Connection to 10.0.2.2 closed" && sleep 1 &&
        line "apk add -q git python3 py3-pip; echo; echo installed" && saw 1 "^installed" 60 &&
        line "git clone -q $address/project.git && pip install -q requests && python3 project/ask.py $address/hello" &&
        saw 1 "^requests hello from your PC" 60
    echo quit 2> /dev/null
} | vm -nic user,model=e1000

grep -q "^requests hello from your PC" "$log" && grep -q "F10Quit" "$log" || failed
echo "Programs from Alpine's store work: htop, ssh, git, and Python with a package from pip."
