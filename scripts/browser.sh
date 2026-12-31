#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
port=${TEST_PORT:-18842}
./build/dashboard "$port" &
server=$!
trap 'kill "$server" 2>/dev/null || true; wait "$server" 2>/dev/null || true' EXIT
for attempt in {1..50}; do
    kill -0 "$server" || exit 1
    if curl -fs "http://127.0.0.1:$port/" >/dev/null; then
        kill -0 "$server" || exit 1
        if [[ ${1:-} == pages ]]; then
            node tests/pages.cjs "$port"
            exit 0
        fi
        node tests/dashboard.cjs "$port"
        node tests/lab.cjs "$port"
        exit 0
    fi
    sleep 0.1
done
echo "Dashboard did not start on port $port" >&2
exit 1
