#!/usr/bin/env bash
# concurrency test: parallel cancel/status/fetch on one job, then worker TERM with K=3
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIR=$(mktemp -d); cd "$DIR"; PORT=15065; S= W=
trap 'for p in "$W" "$S"; do [[ -z $p ]] || kill -TERM "$p" 2>/dev/null || true; done; for p in "$W" "$S"; do [[ -z $p ]] || wait "$p" 2>/dev/null || true; done; echo "Concurrent evidence: $DIR"' EXIT
trap 'echo "FAIL concurrency line $LINENO"' ERR
C(){ timeout 4 "$ROOT/client" 127.0.0.1 "$PORT" "$@"; }
wait_status(){
 for i in {1..100}; do [[ $(C status "$1") == "$1 $2" ]] && return; sleep .05; done
 return 1
}
"$ROOT/server" "$PORT" >server.log 2>&1 & S=$!
sleep .2
"$ROOT/worker" 127.0.0.1 "$PORT" 3 >worker.log 2>&1 & W=$!
sleep .2
A=$(C submit 'sleep 71 & wait' 100)
wait_status "$A" RUNNING
sleep .1
pids=()
for n in {1..8}; do
 (rc=0; C cancel "$A" >"cancel-$n" || rc=$?; echo "$rc" >"rc-$n") & pids+=("$!")
 (C status "$A" >"status-$n") & pids+=("$!")
 (rc=0; C fetch "$A" >"fetch-$n" 2>"err-$n" || rc=$?; echo "$rc" >"fetch-rc-$n") & pids+=("$!")
done
for p in "${pids[@]}"; do wait "$p"; done
success=0
for n in {1..8}; do
 if [[ $(cat "rc-$n") == 0 ]]; then [[ $(cat "cancel-$n") == "$A CANCELLED" ]]; success=$((success+1))
 else [[ $(cat "rc-$n") == 1 && $(cat "cancel-$n") == "$A ALREADY FINISHED" ]]; fi
 [[ $(cat "status-$n") == "$A RUNNING" || $(cat "status-$n") == "$A CANCELLED" ]]
 if [[ $(cat "fetch-rc-$n") == 1 ]]; then [[ $(cat "err-$n") == "$A NOT FINISHED" && ! -s "fetch-$n" ]]
 else [[ $(cat "fetch-rc-$n") == 0 && ! -s "fetch-$n" ]]; fi
done
(( success >= 1 ))
[[ $(grep -c "^STATE $A CANCELLED$" jobs.log) == 1 ]]
wait_status "$A" CANCELLED
echo "PASS concurrent cancel/status/fetch: $success cancel successes, one journal terminal state"
ids=()
for n in {72..74}; do ids+=("$(C submit "sleep $n & wait" 100)"); done
for id in "${ids[@]}"; do wait_status "$id" RUNNING; done
sleep .2
mapfile -t groups < <(ps -o pgid= --ppid "$W" | tr -d ' ')
[[ ${#groups[@]} == 3 ]]; ps -o pid,ppid,pgid,stat,comm --ppid "$W" | tee groups.log
kill -TERM "$W"
for i in {1..20}; do kill -0 "$W" 2>/dev/null || break; sleep .1; done
! kill -0 "$W" 2>/dev/null
wait "$W"; W=
for id in "${ids[@]}"; do wait_status "$id" 'KILLED SIGNAL 9'; done
for g in "${groups[@]}"; do ! ps -eo pgid= | awk -v g="$g" '$1==g{found=1} END{exit !found}'; done
echo 'PASS TERM with K=3: all groups gone, all jobs report KILLED SIGNAL 9'
