#!/usr/bin/env bash
# main acceptance test for Team 6, run from project root on a clean Ubuntu VM
# needs only bash and standard Ubuntu tools
set -euo pipefail
export LC_ALL=C
ROOT=$(pwd)
PORT=5000
DIR=$(mktemp -d "${TMPDIR:-/tmp}/soc3010-t6.XXXXXX")
SPID= WPID= SILENT=
row=0
fail(){ printf 'FAIL row %s: %s (logs: %s)\n' "$row" "$*" "$DIR" >&2; exit 1; }
cleanup(){
  for p in "$SILENT" "$WPID" "$SPID"; do
    [[ -z "$p" ]] || kill -TERM "$p" 2>/dev/null || true
  done
  for p in "$SILENT" "$WPID" "$SPID"; do
    if [[ -n "$p" ]]; then
      for _ in {1..20}; do kill -0 "$p" 2>/dev/null || break; sleep .1; done
      # kill only our own processes, no pkill
      kill -KILL "$p" 2>/dev/null || true
      wait "$p" 2>/dev/null || true
    fi
  done
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'echo "FAIL row $row (logs: $DIR)" >&2' ERR
pass(){ printf 'PASS row %s\n' "$row"; }
C(){ timeout 4 ./client 127.0.0.1 "$PORT" "$@"; }
submit(){ local id; id=$(C submit "$@") || return 1; [[ $id =~ ^T6-[1-9][0-9]*$ ]] || return 1; printf '%s\n' "$id"; }
status_is(){ [[ $(C status "$1") == "$1 $2" ]]; }
wait_done(){
  local id=$1 expected=$2 max=$3
  local end=$((SECONDS+max))
  while (( SECONDS <= end )); do
    status_is "$id" "$expected" && return 0
    sleep .1
  done
  fail "expected $id $expected; got $(C status "$id" || true)"
}
fetch_eq(){ C fetch "$1" > fetched; printf '%s' "$2" > expected; cmp -s fetched expected || fail "fetch bytes $1"; }
no_proc(){ if pgrep -xf "$1" >/dev/null; then fail "leftover process: $1"; fi; }
wait_exit(){
  local p=$1
  for _ in {1..20}; do
    if ! kill -0 "$p" 2>/dev/null; then wait "$p" 2>/dev/null || true; return 0; fi
    # finished child can be a zombie until we call wait
    if [[ $(ps -o stat= -p "$p" | cut -c1) == Z ]]; then wait "$p" 2>/dev/null || true; return 0; fi
    sleep .1
  done
  fail "PID $p did not exit within ~2s"
}
start_server(){
  ./server "$PORT" > "server-$1.log" 2>&1 & SPID=$!
  for _ in {1..40}; do
    grep -Fxq "server: listening on port $PORT" "server-$1.log" && return 0
    kill -0 "$SPID" 2>/dev/null || fail "server exited"
    sleep .05
  done
  fail "server startup line"
}
start_worker(){
  ./worker 127.0.0.1 "$PORT" 1 > "worker-$1.log" 2>&1 & WPID=$!
  for _ in {1..40}; do
    if grep -Fxq "worker: connected to 127.0.0.1:$PORT, K=1" "worker-$1.log"; then sleep .2; return 0; fi
    kill -0 "$WPID" 2>/dev/null || fail "worker exited"
    sleep .05
  done
  fail "worker startup line"
}
# make sure no other process runs the same sleep commands
for cmd in 'sleep 100' 'sleep 30' 'sleep 3' 'sleep 2'; do
  if pgrep -xf "$cmd" >/dev/null; then fail "run on isolated VM: existing $cmd"; fi
done
row=1
make -C "$ROOT"
for x in server worker client; do [[ -x "$ROOT/$x" ]] || fail "missing $x"; cp "$ROOT/$x" "$DIR/"; done
cd "$DIR"
start_server initial; start_worker initial; pass

row=2
A=$(submit 'echo hello' 10)
sleep 2
status_is "$A" 'DONE 0' || fail 'echo status'
fetch_eq "$A" $'hello\n'; pass

row=3
B=$(submit 'exit 3' 10); C3=$(submit 'ls /nonexistent' 10)
wait_done "$B" 'DONE 3' 4; wait_done "$C3" 'DONE 2' 4
fetch_eq "$B" ''
C fetch "$C3" > fetched; grep -q 'No such file' fetched || fail 'stderr missing'; pass

row=4
A=$(submit 'sleep 100' 2); sleep 4
status_is "$A" 'KILLED TIMEOUT' || fail 'timeout classification'
no_proc 'sleep 100'; pass

row=5
A=$(submit 'sleep 30' 60); sleep 1
status_is "$A" RUNNING || fail 'not running before cancel'
[[ $(C cancel "$A") == "$A CANCELLED" ]] || fail 'cancel response'
status_is "$A" CANCELLED || fail 'cancel status'
no_proc 'sleep 30'; pass

row=6
J=(); for _ in {1..3}; do J+=("$(submit 'sleep 3' 10)"); done
deadline=$((SECONDS+12))
while :; do
  count=$(pgrep -xfc 'sleep 3' || true)
  (( count <= 1 )) || fail 'K exceeded'
  done_n=0; for id in "${J[@]}"; do if status_is "$id" 'DONE 0'; then done_n=$((done_n+1)); fi; done
  (( done_n == 3 )) && break
  (( SECONDS <= deadline )) || fail 'jobs not done in 12s'
  sleep .5
done
pass

row=7
pids=()
for n in {1..8}; do timeout 2 ./client 127.0.0.1 "$PORT" submit 'sleep 2' 10 > "id-$n" & pids+=("$!"); done
for p in "${pids[@]}"; do wait "$p" || fail 'parallel submit exceeded 2s'; done
mapfile -t J < <(cat id-{1..8})
[[ ${#J[@]} -eq 8 && $(printf '%s\n' "${J[@]}" | sort -u | wc -l) -eq 8 ]] || fail 'not 8 distinct IDs'
deadline=$((SECONDS+25))
for id in "${J[@]}"; do [[ $id =~ ^T6-[1-9][0-9]*$ ]] || fail 'bad id'; wait_done "$id" 'DONE 0' "$((deadline-SECONDS))"; done
pass

row=8
# silent connection (like nc) must not block other clients
( exec 7<>/dev/tcp/127.0.0.1/"$PORT"; read -r -t 10 -u 7 _ || true ) & SILENT=$!
sleep .2
A=$(timeout 2 ./client 127.0.0.1 "$PORT" submit 'echo x' 10) || fail 'silent client blocks others'
[[ $A =~ ^T6-[1-9][0-9]*$ ]] || fail 'bad id'
kill -TERM "$SILENT" 2>/dev/null || true; wait "$SILENT" 2>/dev/null || true; SILENT=
wait_done "$A" 'DONE 0' 4; pass

row=9
rc=0; result=$(C status T6-99999) || rc=$?
[[ $rc == 2 && $result == 'T6-99999 UNKNOWN' ]] || fail 'unknown ID contract'; pass

row=10
ps -o pid,ppid,stat,comm --ppid "$WPID" > zombies.log || true
if awk 'NR>1 && $3 ~ /^Z/ {found=1} END{exit !found}' zombies.log; then fail 'zombie'; fi; pass

row=11
sleep .4
fds(){ ls "/proc/$1/fd" | wc -l; }
sb=$(fds "$SPID"); wb=$(fds "$WPID")
for _ in {1..100}; do id=$(submit 'echo hi' 10); wait_done "$id" 'DONE 0' 4; done
sleep .4
sa=$(fds "$SPID"); wa=$(fds "$WPID")
printf 'server %s -> %s; worker %s -> %s\n' "$sb" "$sa" "$wb" "$wa" > fd-counts.log
[[ $sb == "$sa" && $wb == "$wa" ]] || fail 'FD count changed'; pass

row=12
A=$(submit 'sleep 30' 60); sleep 1
kill -TERM "$WPID"; wait_exit "$WPID"; WPID=
status_is "$A" 'KILLED SIGNAL 9' || fail 'shutdown status'
no_proc 'sleep 30'
kill -TERM "$SPID"; wait_exit "$SPID"; SPID=
start_server after-term; pass

row=13
kill -TERM "$SPID"; wait_exit "$SPID"; SPID=
# move old test state away, project root is not touched
mv jobs.log jobs-before-row13.log
[[ ! -d out ]] || mv out out-before-row13
start_server recovery-before; start_worker recovery-before
A=$(submit 'echo a' 10); sleep 2; status_is "$A" 'DONE 0' || fail 'A not done'
B=$(submit 'sleep 4' 20); C13=$(submit 'echo c' 10); sleep 1
status_is "$B" RUNNING || fail 'B not running'
status_is "$C13" QUEUED || fail 'C not queued'
kill -KILL "$SPID"; wait "$SPID" 2>/dev/null || true; SPID=
kill -TERM "$WPID" 2>/dev/null || true; wait_exit "$WPID"; WPID=
start_server recovery-after; start_worker recovery-after
sleep 12
for id in "$A" "$B" "$C13"; do status_is "$id" 'DONE 0' || fail "recovery status $id"; done
fetch_eq "$A" $'a\n'; fetch_eq "$C13" $'c\n'
D=$(submit 'echo d' 10)
[[ $D != "$A" && $D != "$B" && $D != "$C13" ]] || fail 'ID reuse'
(( ${D#T6-} > ${C13#T6-} )) || fail 'ID did not increase'
wait_done "$D" 'DONE 0' 4
pass
printf 'All 13 rows passed; logs retained at %s\n' "$DIR"
