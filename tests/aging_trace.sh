#!/usr/bin/env bash
# aging test: old low-priority job waits 50s without workers, then must run before a new high-priority job
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIR=$(mktemp -d); cd "$DIR"; PORT=15063
S= W=
trap 'for p in "$W" "$S"; do [[ -z $p ]] || kill -TERM "$p" 2>/dev/null || true; done; for p in "$W" "$S"; do [[ -z $p ]] || wait "$p" 2>/dev/null || true; done; echo "Aging evidence: $DIR"' EXIT
"$ROOT/server" "$PORT" >server.log 2>&1 & S=$!
sleep .2
# client shortcut
C(){ "$ROOT/client" 127.0.0.1 "$PORT" "$@"; }
L=$(C submit 'echo aged' 10 0)
echo "submitted $L priority 0 at $(date +%s)"
sleep 50
H=$(C submit 'echo new' 10 9)
echo "submitted $H priority 9 at $(date +%s)"
"$ROOT/worker" 127.0.0.1 "$PORT" 1 >worker.log 2>&1 & W=$!
for i in {1..100}; do
 if [[ $(C status "$L") == "$L DONE 0" && $(C status "$H") == "$H DONE 0" ]]; then break; fi
 sleep .1
done
[[ $(C status "$L") == "$L DONE 0" && $(C status "$H") == "$H DONE 0" ]]
mapfile -t order < <(grep '^server: dispatch ' server.log | awk '{print $4}')
[[ "${order[*]}" == "$L $H" ]]
grep '^server: dispatch ' server.log
echo 'PASS aging: old priority 0 beats new priority 9'
