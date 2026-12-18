# Team 6 — verification, demo and report
## Professor's exact 13 rows
Run in a clean disposable directory on Ubuntu; $C denotes ./client 127.0.0.1 5000. Preserve original repo and journal. tests/selfcheck.sh automates these with deadlines; it is the acceptance harness; actual results are delivered separately as evidence.

| # | Action | Expected proof |
|---:|---|---|
| 1 | make; ./server 5000 &; ./worker 127.0.0.1 5000 1 & | 3 root executable files; exact start lines |
| 2 | submit "echo hello" 10; 2s later status & fetch | T6-n; DONE 0; hello + LF |
| 3 | submit "exit 3" 10; submit "ls /nonexistent" 10 | DONE 3 and DONE 2; ls output contains No such file (stderr) |
| 4 | submit "sleep 100" 2; after 4s status; pgrep -xf "sleep 100" | KILLED TIMEOUT, no matching process |
| 5 | submit "sleep 30" 60; after 1s status/cancel/status; pgrep -xf "sleep 30" | RUNNING; CANCELLED; CANCELLED; no sleep |
| 6 | K=1, three sleep 3 jobs; pgrep -xfc "sleep 3" each 0.5s | max count 1; all DONE 0 ≤12s |
| 7 | eight clients simultaneously, each submit "sleep 2" 10 | 8 unique IDs ≤2s; all DONE 0 ≤25s |
| 8 | nc 127.0.0.1 5000 sends nothing; submit "echo x" 10 | new ID ≤2s |
| 9 | status T6-99999 | T6-99999 UNKNOWN, rc2 |
| 10 | ps -o pid,ppid,stat,comm --ppid "$WPID" | no Z |
| 11 | ls /proc/PID/fd (count with wc -l) before/after 100 echo hi jobs | same server AND worker count after all sessions/report cleanup |
| 12 | submit "sleep 30" 60; 1s later kill -TERM worker PID; 2s later status & pgrep; kill -TERM server PID and immediately restart after exit | KILLED SIGNAL 9, no sleep, worker exited; server ≤2s + immediate rebind |
| 13 | fresh jobs.log; server + worker K1; A=echo a, wait 2s; B=sleep 4, C=echo c; wait 1s kill -9 server, TERM worker if alive; restart both; after 12s status A/B/C, fetch A/C, submit D=echo d | A/B/C DONE 0; fetch a,c; D unique after all IDs; B RUNNING→QUEUED→RUNNING on replay |

The script compares exact stdout and client exit, with bounded wait. pgrep is system-wide: use isolated VM with no unrelated jobs matching these commands; never kill unrelated processes. nc is useful manually but automated harness uses Bash /dev/tcp (no extra package). Use distinct log paths per restart to preserve evidence.

## Additional tests, priorities
| Test | Expected / reason |
|---|---|
| Fragmented SUBMIT over TCP, kill halfway before LF | no job allocation; normal client still works |
| Send complete SUBMIT then disconnect before reply | accepted journal line can exist; unique next ID, server survives EPIPE |
| write two pieces of quoted cmd; spaces/pipes/redirections | shell semantics, no token loss |
| output empty, no trailing LF, NUL (printf 'a\\000b'), 256KiB+ | byte-exact fetch using cmp, no strlen/truncation, no pipe hang |
| fetch queued and running; cancel queued, twice, terminal; unknown all verbs | specified stdout/stderr/rc; queued cancel never dispatched, output empty |
| K=3 + multiple workers | each active ≤K; no duplicated assignment; all finish |
| final job exits 143 normally vs direct kill child with SIGTERM | DONE 143 vs KILLED SIGNAL 15 when shell actually signalled |
| two children exit same tick | all reaped, no zombie, no lost status |
| shell spawns sleep and waits (e.g. sleep 100 & wait) | cancel/timeout kills group; pgrep finds no leftover |
| user kills direct job child (safe test VM) | KILLED SIGNAL n, worker survives |
| concurrent submit/cancel/status/fetch for one job | no double dispatch, terminal immutable, never success before commit |
| server TERM while silent client connected | server exits/rebind within 2s; no handler deadlock |
| server killed while worker busy K=3 | worker kills/reaps or TERM; B/C jobs requeued on restart |
| SIGKILL worker while server remains | policy requeues only unconfirmed jobs, replacement runs; special risk: detached descendants if worker killed before cleanup; manual isolated process group cleanup; graceful TERM is required |
| torn journal tail appended without LF | journal_open trims; prior complete jobs preserved; no extra appended replay lines |
| crash after output rename/before terminal log | rerun, output overwritten only nonterminal; don't lose previously terminal results |
| crash after terminal append/before ACK | terminal output retained, no rerun |
| fsync/permission/disk full failure (isolated fault injection) | no accepted-but-lost job / no false OK; no append after partial journal |
| comparator synthetic timestamps, priority trace real | highest effective then seq; aged 0 wins new 9 |
| 100 short jobs with fixed baseline FD counts | descriptor counts constant, no zombies |
| 1000 short clients / memory checks | no unbounded live connection contexts, thread resources or output buffers; historical job table expected growth |
| malformed fields, invalid K, timeout 0, priority 10, oversize LF, incomplete hex | bounded rejection, no crash, no leaked FD |
| server unavailable | exact stderr and rc3, worker doesn't hang |
| scripts on fresh clone + make clean/make | correct three binaries; no dependency beyond build-essential for build |

Optional development tools (not required by project build): ASan/UBSan (gcc flags -fsanitize=address,undefined -fno-omit-frame-pointer), TSan for server pthread races in separate build, valgrind if installed. No sanitizer result is claimed yet. Track running workers under ps; RSS alone not proof of leak (allocator may retain freed memory). For race testing record actual failure/reproducer and fix. gdb thread apply all bt or /proc/<pid>/wchan can help diagnose hangs (if installed/permissions allow). Never attach to unrelated processes.

## Live demo (1–2 minutes)
Prepare two Ubuntu VMs or two physical laptops on same reachable network. Slide 27 bridged network: in VM settings use Bridged Adapter (or a VM network with cross-VM reachability; not two loopbacks). Check ip a on both; use actual non-lo inet address; ping optional if ICMP blocked; test TCP via ./client. Port 5000 on trusted classroom network; firewall rules only if needed. No public internet exposure. Each screen shared. If DHCP changes, get IP again.

Before call: fresh uploaded commit checked out, make, git log -1; do not deploy later updates; clean journal only in separate demo directory if desired. All 6 members join camera on. Server machine (example address 192.168.1.23), Terminal S:

    ip a
    ./server 5000 >server.log 2>&1 & SPID=$!
    echo "$SPID"

Worker machine, Terminal W:

    ip a
    ./worker 192.168.1.23 5000 1 >worker.log 2>&1 & WPID=$!
    echo "$WPID"

Client machine (can be S), Terminal C:

    HOST=192.168.1.23
    A=$(./client "$HOST" 5000 submit "echo hello" 10)
    echo "$A"
    ./client "$HOST" 5000 status "$A"
    ./client "$HOST" 5000 fetch "$A"
    B=$(./client "$HOST" 5000 submit "sleep 4; echo recovered" 20)
    C=$(./client "$HOST" 5000 submit "echo queued" 10)
    echo "$B $C"
    ./client "$HOST" 5000 status "$B"
    ./client "$HOST" 5000 status "$C"

Wait for A DONE before fetch; B RUNNING and C QUEUED before crash. Then on S:

    kill -9 "$SPID"
    wait "$SPID" 2>/dev/null || true

On W:

    kill -TERM "$WPID" 2>/dev/null || true
    wait "$WPID" 2>/dev/null || true

On S:

    ./server 5000 >server-restart.log 2>&1 & SPID=$!
    tail -n 12 jobs.log

On W:

    ./worker 192.168.1.23 5000 1 >worker-restart.log 2>&1 & WPID=$!

On C: after B and C finish:

    ./client "$HOST" 5000 status "$A"
    ./client "$HOST" 5000 fetch "$A"
    ./client "$HOST" 5000 status "$B"
    ./client "$HOST" 5000 fetch "$B"
    ./client "$HOST" 5000 status "$C"
    ./client "$HOST" 5000 fetch "$C"

Examiner may interrupt. Don't play a pre-recording. Have terminals ready:

    ps -o pid,ppid,pgid,stat,comm --ppid "$WPID"
    pgrep -xf "sleep 100"
    ls /proc/"$WPID"/fd | wc -l
    ls /proc/"$SPID"/fd | wc -l
    kill -TERM "$WPID"
    kill -TERM "$SPID"

For changing K: K supplied on worker start; stop gracefully and restart with K=3 (unless examiner requires runtime K change: explain assignment contract only command line, optional extension requires renegotiated capacity, never silently change busy below current). Direct SIGKILL testing should be in isolated VM because worker cannot handle it. Direct job signals use PID shown by ps, not guessed. Change policy using JOB_POLICY=fifo or comparator and rebuild. Rehearse actual commands.

## Report.pdf (final after implementation, ≤4 pages)
Exactly six headings, in order:
1. Design in one diagram — server/client/worker, machine boundaries, TCP, table+jobs.log+out.
2. The protocol — actual messages, fields, sender, reply, fetch length prefix.
3. The policy and a trace that proves it — two sentences + actual trace showing priority/aging, timestamps and job IDs.
4. Part 2: the journal — actual format and restart order, a non-idempotent command (printf X >> counter.txt).
5. One real failure — actual log lines, root cause, changed code, rerun result; no fabricated failure or screenshot.
6. Who owns what — real six names+components matching README; identify leader.
Suggested layout: p1 diagram and protocol; p2 policy and trace; p3 journal and real failure; p4 ownership and minimal remaining evidence if needed. No title-only page. English report (course English); comments English, concise.

## Upload and repository
README first commit names team 6 and six owners; existing history honest. Branches per component, integrate often; each member makes meaningful commits using GitHub email. git status --short; git log -1; make clean; make; tests; git diff; git archive --format=zip -o ../SOC3010_T6.zip HEAD after committing report.pdf. ZIP and repository URL same commit. No jobs.log/out/build outputs or personal credentials. No late upload; eClass URL text area, ZIP, report.pdf. Open final PDF and verify ≤4 pages. Book slot before 18 Dec 23:59.
