#!/usr/bin/env bash
# recovery tests; everything runs in a temp dir, project files are not touched
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIR=$(mktemp -d); PORT=15062; S= W=
cleanup(){
 for p in "$W" "$S"; do [[ -z $p ]] || kill -TERM "$p" 2>/dev/null || true; done
 for p in "$W" "$S"; do [[ -z $p ]] || wait "$p" 2>/dev/null || true; done
 echo "Recovery evidence: $DIR"
}
trap cleanup EXIT
trap 'echo "FAIL recovery line $LINENO"' ERR
cd "$DIR"; cp "$ROOT"/{server,worker,client} .
C(){ timeout 8 ./client 127.0.0.1 "$PORT" "$@"; }
start(){
 ./server "$PORT" > "server-$1.log" 2>&1 & S=$!
 for i in {1..60}; do grep -q listening "server-$1.log" && return; sleep .05; done
 return 1
}
worker(){ ./worker 127.0.0.1 "$PORT" "$2" > "worker-$1.log" 2>&1 & W=$!; sleep .2; kill -0 "$W"; }
stop(){
 kill -TERM "$S"; wait "$S"; S=
}
status(){
 for i in {1..160}; do [[ $(C status "$1") == "$1 $2" ]] && return; sleep .05; done
 echo "unexpected status $(C status "$1")"; return 1
}
start boundaries
A=$(C submit 'echo preserved' 10)
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
printf 'HELLO 1\n' >&7; read -r -u 7 line; [[ $line == 'OK WORKER '* ]]
printf 'POLL\n' >&7; read -r -u 7 line; [[ $line == "RUN $A "* ]]
printf 'REPORT_BEGIN %s DONE 0 3\n' "$A" >&7; read -r -u 7 line; [[ $line == OK ]]
printf 'REPORT_DATA %s 610062\n' "$A" >&7; read -r -u 7 line; [[ $line == OK ]]
[[ ! -e out/"$A".out && $(C status "$A") == "$A RUNNING" ]]
! grep -q "^STATE $A DONE" jobs.log
printf 'REPORT_END %s\n' "$A" >&7; read -r -u 7 line; [[ $line == OK ]]
printf 'a\000b' >expected; cmp expected out/"$A".out
grep -Fx "STATE $A DONE 0" jobs.log
exec 7>&-
# kill -9 the server after a finished report, output must still be there
kill -KILL "$S"; wait "$S" 2>/dev/null || true; S=
start after-final
C fetch "$A" >fetched; cmp expected fetched; status "$A" 'DONE 0'
echo "PASS recovery: output before final journal; survives kill -9"
# simulate crash after output file is written but before journal DONE
B=$(C submit 'printf rerun' 10)
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
printf 'HELLO 1\n' >&7; read -r -u 7 line
printf 'POLL\n' >&7; read -r -u 7 line; [[ $line == "RUN $B "* ]]
printf 'stale output' >out/"$B".out
kill -KILL "$S"; wait "$S" 2>/dev/null || true; S=; exec 7>&-
start after-orphan; status "$B" QUEUED
worker replacement 1; status "$B" 'DONE 0'; [[ $(C fetch "$B") == rerun ]]
C fetch "$A" >fetched; cmp expected fetched
echo "PASS recovery: emulated orphan output overwritten, terminal output untouched"
kill -TERM "$W"; wait "$W"; W=
# output dir not writable: job goes back to queue and runs again later
if [[ $(id -u) != 0 ]]; then
 chmod 500 out
 C3=$(C submit 'printf retry' 10)
 worker permission 1 || true
 for i in {1..80}; do if ! kill -0 "$W" 2>/dev/null; then break; fi; sleep .05; done
 wait "$W" || true; W=
 status "$C3" QUEUED
 ! grep -q "^STATE $C3 DONE" jobs.log
 chmod 700 out
 worker permission-fixed 1; status "$C3" 'DONE 0'; [[ $(C fetch "$C3") == retry ]]
 kill -TERM "$W"; wait "$W"; W=
 echo "PASS recovery: output permission fault; no false final state"
else echo "SKIP permission injection as root"; fi
stop
# journal hits file size limit: earlier records must stay, no fake id returned
mv jobs.log durable.log; mv out durable-out
(ulimit -f 1; exec ./server "$PORT") >server-limited.log 2>&1 & S=$!
for i in {1..60}; do grep -q listening server-limited.log && break; sleep .05; done
D=$(C submit 'echo safe' 10)
long=$(printf '%02000d' 0)
rc=0; C submit "echo $long" 10 >unexpected-id 2>error || rc=$?
[[ $rc != 0 && ! -s unexpected-id ]]
wait "$S" 2>/dev/null || true; S=
start after-limit
[[ $(C status "$D") == "$D QUEUED" ]]
[[ $(C status T6-2 || true) == 'T6-2 UNKNOWN' ]]
echo "PASS recovery: limited journal, no false accepted ID, torn tail trimmed"
stop
