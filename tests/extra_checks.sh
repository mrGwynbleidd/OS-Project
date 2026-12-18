#!/usr/bin/env bash
# extra tests; we only kill processes that this script started
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIR=$(mktemp -d)
PORT=15061
S= W= W2=
cleanup(){
  for p in "$W" "$W2" "$S"; do [[ -z $p ]] || kill -TERM "$p" 2>/dev/null || true; done
  for p in "$W" "$W2" "$S"; do [[ -z $p ]] || wait "$p" 2>/dev/null || true; done
  echo "Extra evidence: $DIR"
}
trap cleanup EXIT
trap 'echo "FAIL at line $LINENO"' ERR
cd "$DIR"
cp "$ROOT"/{server,worker,client} .
C(){ timeout 8 ./client 127.0.0.1 "$PORT" "$@"; }
startS(){ ./server "$PORT" > "server-$1.log" 2>&1 & S=$!; for i in {1..60}; do grep -q 'server: listening' "server-$1.log" && return; sleep .05; done; return 1; }
startW(){ ./worker 127.0.0.1 "$PORT" "$2" > "worker-$1.log" 2>&1 & W=$!; for i in {1..60}; do grep -q 'worker: connected' "worker-$1.log" && return; sleep .05; done; return 1; }
stopW(){ kill -TERM "$W"; wait "$W"; W=; }
stopS(){ kill -TERM "$S"; wait "$S"; S=; }
wait_status(){
  local id=$1 expected=$2
  for i in {1..160}; do [[ $(C status "$id") == "$id $expected" ]] && return; sleep .05; done
  echo "expected $id $expected got $(C status "$id")"; return 1
}
pass(){ echo "PASS extra: $*"; }
startS main
# request without \n is ignored, request split in parts but with \n is accepted
( exec 7<>/dev/tcp/127.0.0.1/"$PORT"; printf 'SUBMIT 10 0 echo never' >&7 )
sleep .15
! grep -q SUBMIT jobs.log
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
printf 'SUBMIT 10 0 printf ' >&7; sleep .1; printf "'a b'\n" >&7
IFS= read -r -u 7 line; [[ $line == 'OK T6-1' ]]; exec 7>&-
# client sends submit and disconnects - job must still be saved
( exec 7<>/dev/tcp/127.0.0.1/"$PORT"; printf 'SUBMIT 10 0 echo accepted\n' >&7 )
sleep .2
[[ $(C status T6-2) == 'T6-2 QUEUED' ]]
pass "partial TCP and disconnect; durable full request"
rc=0; C fetch T6-1 >fetched 2>error || rc=$?
[[ $rc == 1 && ! -s fetched && $(cat error) == 'T6-1 NOT FINISHED' ]]
[[ $(C cancel T6-2) == 'T6-2 CANCELLED' ]]
rc=0; x=$(C cancel T6-2) || rc=$?; [[ $rc == 1 && $x == 'T6-2 ALREADY FINISHED' ]]
C fetch T6-2 >fetched; [[ ! -s fetched ]]
for verb in status cancel fetch; do rc=0; x=$(C "$verb" T6-99999) || rc=$?; [[ $rc == 2 && $x == 'T6-99999 UNKNOWN' ]]; done
pass "queued cancel, unfinished fetch, unknown and already finished"
# two workers (K=3 and K=2): check parallel groups and that no job is sent twice
startW parallel 3
./worker 127.0.0.1 "$PORT" 2 >worker-second.log 2>&1 & W2=$!
sleep .2
wait_status T6-1 'DONE 0'; [[ $(C fetch T6-1) == 'a b' ]]
ids=(); for n in {1..5}; do ids+=("$(C submit 'sleep 2; printf x' 15)"); done
sleep .4
ps -o pid,ppid,pgid,stat,comm --ppid "$W,$W2" | tee parallel-ps.log
[[ $(awk 'NR>1 {n++} END {print n+0}' parallel-ps.log) == 5 ]]
for id in "${ids[@]}"; do wait_status "$id" 'DONE 0'; [[ $(C fetch "$id") == x ]]; done
for id in "${ids[@]}"; do [[ $(grep -c "^STATE $id RUNNING$" jobs.log) == 1 ]]; done
pass "K=3 plus K=2; no duplicate dispatch"
kill -TERM "$W2"; wait "$W2"; W2=
A=$(C submit "printf 'a\\000b'; printf err >&2; head -c 262144 /dev/zero" 10)
wait_status "$A" 'DONE 0'
{ printf 'a\000berr'; head -c 262144 /dev/zero; } >expected
C fetch "$A" >fetched; cmp expected fetched
pass "binary fetch with NUL and 256 KiB of output"
A=$(C submit 'exit 143' 10); wait_status "$A" 'DONE 143'
A=$(C submit 'sleep 60 & wait' 60); wait_status "$A" RUNNING
for i in {1..40}; do pid=$(ps -o pid= --ppid "$W" | head -1 | tr -d ' '); [[ -n $pid ]] && break; sleep .05; done
[[ -n $pid ]]; sleep .2
ps -o pid,ppid,pgid,stat,comm -g "$pid" > signal-ps.log || true
kill -TERM "$pid"; wait_status "$A" 'KILLED SIGNAL 15'
! ps -eo pgid=,stat= | awk -v g="$pid" '$1==g {found=1} END{exit !found}'
pass "normal exit 143 vs real signal 15; group drained"
A=$(C submit 'sleep 60 & wait' 60); wait_status "$A" RUNNING; sleep .2
pid=$(ps -o pid= --ppid "$W" | head -1 | tr -d ' ')
[[ -n $pid ]]; [[ $(C cancel "$A") == "$A CANCELLED" ]]
! ps -eo pgid=,stat= | awk -v g="$pid" '$1==g {found=1} END{exit !found}'
pass "cancel ACK after entire group disappears"
# fake worker takes a job and disconnects without a report,
# server must put the job back to QUEUED
stopW
A=$(C submit 'echo retried' 10)
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
printf 'HELLO 1\n' >&7; IFS= read -r -u 7 line; [[ $line == 'OK WORKER '* ]]
printf 'POLL\n' >&7; IFS= read -r -u 7 line; [[ $line == "RUN $A "* ]]
[[ $(C status "$A") == "$A RUNNING" ]]
exec 7>&-; wait_status "$A" QUEUED
startW retry 1; wait_status "$A" 'DONE 0'; [[ $(C fetch "$A") == retried ]]
pass "lost worker assignment requeued without fake DONE"
# broken report: fewer bytes than announced must be rejected
stopW
A=$(C submit 'echo complete' 10)
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
printf 'HELLO 1\n' >&7; read -r -u 7 line
printf 'POLL\n' >&7; read -r -u 7 line; [[ $line == "RUN $A "* ]]
printf 'REPORT_BEGIN %s DONE 0 2\n' "$A" >&7; read -r -u 7 line; [[ $line == OK ]]
printf 'REPORT_DATA %s 78\n' "$A" >&7; read -r -u 7 line; [[ $line == OK ]]
[[ $(C status "$A") == "$A RUNNING" ]]
! grep -q "^STATE $A DONE" jobs.log
printf 'REPORT_END %s\n' "$A" >&7; read -r -u 7 line; [[ $line == 'ERR 1 BAD REPORT' ]]
exec 7>&-; wait_status "$A" QUEUED
startW partial 1; wait_status "$A" 'DONE 0'; [[ $(C fetch "$A") == complete ]]
[[ -f out/"$A".out ]]; pass "short report rejected; no final journal before output"
stopW
# priority order with three levels, submitted while no worker is running
L=$(C submit 'echo low' 10 0); H=$(C submit 'echo high' 10 9); M=$(C submit 'echo mid' 10 4)
startW trace 1
for id in "$L" "$H" "$M"; do wait_status "$id" 'DONE 0'; done
mapfile -t order < <(grep -E "^STATE ($L|$H|$M) RUNNING$" jobs.log | awk '{print $2}')
[[ "${order[*]}" == "$H $M $L" ]]
grep -E "dispatch .*($L|$H|$M) " server-main.log | tee priority-trace.log
pass "real priority trace"
stopW
# fast unit test of the scheduler compare function (aging and FIFO)
cat > scheduler-test.c <<'C'
#include "scheduler.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
  Job high={.id=2,.priority=9,.submitted=100,.result={QUEUED,0}};
  Job low={.id=1,.priority=0,.submitted=50,.result={QUEUED,0},.next=&high};
  assert(choose_next_locked(&low,100,0)==&low);
  low.submitted=100;assert(choose_next_locked(&low,100,0)==&high);
  assert(choose_next_locked(&low,100,1)==&low);
  puts("aging: score 10 beats 9; FIFO: older id wins");
}
C
gcc -Wall -Wextra -I"$ROOT/src" scheduler-test.c "$ROOT/src/scheduler.c" -o scheduler-test
./scheduler-test
pass "aging and FIFO comparator"
# half-written last journal line is dropped, old results stay
stopS
printf 'SUBMIT T6-99999 10 0 1 torn' >>jobs.log
startS torn
[[ $(C status "$A") == "$A DONE 0" && $(C fetch "$A") == complete ]]
D=$(C submit 'echo next' 10)
(( ${D#T6-} == ${M#T6-}+1 ))
! grep -q '99999' jobs.log
startW torn 1; wait_status "$D" 'DONE 0'
pass "torn tail trimmed; IDs continue; terminal outputs kept"
# many connections and bad input must not leak fds or leave zombies
sleep .2; sb=$(ls /proc/"$S"/fd | wc -l); wb=$(ls /proc/"$W"/fd | wc -l)
for i in {1..1000}; do C status "$D" >/dev/null; done
for args in '0 0' '10 10' '-1 0'; do
  (exec 7<>/dev/tcp/127.0.0.1/"$PORT"; printf 'SUBMIT %s echo x\n' "$args" >&7; read -r -u 7 line; [[ $line == 'ERR 1 BAD REQUEST' ]])
done
sleep .3
sa=$(ls /proc/"$S"/fd | wc -l); wa=$(ls /proc/"$W"/fd | wc -l)
echo "FD server $sb -> $sa; worker $wb -> $wa"
[[ $sb == "$sa" && $wb == "$wa" ]]
! ps -o stat= --ppid "$W" | grep -q '^Z'
pass "1000 connections, malformed fields, stable descriptors and no zombies"
stopW
exec 7<>/dev/tcp/127.0.0.1/"$PORT"
stopS; exec 7>&-
rc=0; C status "$D" 2>error || rc=$?
[[ $rc == 3 && $(cat error) == "client: cannot connect to 127.0.0.1:$PORT" ]]
pass "TERM with silent socket and exact connect error"
