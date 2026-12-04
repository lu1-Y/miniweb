#!/usr/bin/env bash
# Smoke tests. Start `./miniweb` first (or let this script start/stop it).
set -u

HOST=${HOST:-127.0.0.1}
PORT=${PORT:-8080}
BASE="http://${HOST}:${PORT}"
BIN=${BIN:-./miniweb}
FAILED=0

check() {
    local name="$1" expected="$2" actual="$3"
    if [ "$actual" = "$expected" ]; then
        printf '  [PASS] %-38s -> %s\n' "$name" "$actual"
    else
        printf '  [FAIL] %-38s -> %s (expected %s)\n' "$name" "$actual" "$expected"
        FAILED=$((FAILED + 1))
    fi
}

code() { curl -s -o /dev/null --max-time 5 -w '%{http_code}' "$@"; }

STARTED=0
if ! curl -s -o /dev/null --max-time 1 "$BASE/" >/dev/null 2>&1; then
    "$BIN" -c ./miniweb.conf >/dev/null 2>&1 &
    SERVER_PID=$!
    STARTED=1
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        curl -s -o /dev/null --max-time 1 "$BASE/" >/dev/null 2>&1 && break
        sleep 0.2
    done
fi

printf '\nminiweb smoke tests (%s)\n' "$BASE"

check "GET /"                     200 "$(code "$BASE/")"
check "GET /about.html"           200 "$(code "$BASE/about.html")"
check "GET /css/style.css"        200 "$(code "$BASE/css/style.css")"
check "GET /assets/ (listing)"    200 "$(code "$BASE/assets/")"
check "GET /assets/hello.txt"     200 "$(code "$BASE/assets/hello.txt")"
check "GET missing file"          404 "$(code "$BASE/does-not-exist")"
check "POST /"                    405 "$(code -X POST "$BASE/")"
check "PUT /"                     405 "$(code -X PUT "$BASE/")"
check "GET /../README.md"         403 "$(code --path-as-is "$BASE/../README.md")"
check "GET encoded traversal"     403 "$(code --path-as-is "$BASE/%2e%2e/%2e%2e/README.md")"
check "GET /%00"                  400 "$(code --path-as-is "$BASE/%00")"

# GET-only server: use GET with header dump instead of curl -I (HEAD).
ctype=$(curl -s -D - -o /dev/null --max-time 5 "$BASE/css/style.css" | tr -d '\r' | awk -F': ' 'tolower($1)=="content-type"{print $2}')
check "Content-Type for .css"    "text/css; charset=utf-8" "$ctype"

len=$(curl -s -D - -o /dev/null --max-time 5 "$BASE/assets/hello.txt" | tr -d '\r' | awk -F': ' 'tolower($1)=="content-length"{print $2}')
actual=$(curl -s --max-time 5 "$BASE/assets/hello.txt" | wc -c | tr -d ' ')
check "Content-Length matches"    "$len" "$actual"

check "HEAD is rejected"          405 "$(code -X HEAD "$BASE/")"

if [ "$STARTED" = "1" ]; then
    kill -INT "$SERVER_PID" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        kill -0 "$SERVER_PID" 2>/dev/null || break
        sleep 0.2
    done
    kill -TERM "$SERVER_PID" 2>/dev/null || true
    kill -KILL "$SERVER_PID" 2>/dev/null || true
fi

printf '\n'
if [ "$FAILED" -eq 0 ]; then
    echo "All checks passed."
else
    echo "$FAILED check(s) failed."
fi
exit "$FAILED"
