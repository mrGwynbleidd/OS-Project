# Live code walkthrough for six owners (names pending)
The team leader (Shaxriyor) must also pick one owner component. The roster is Shaxriyor, Behruz, Jahongir, Emil, Alibek, Bobur; no role assignments are assumed.

## 1. Protocol and client
Files: src/common.c, protocol.c, client.c; server.c client_request/handler.
- Follow submit: argv -> SUBMIT -> send_line -> read_full_line -> token timeout/priority -> command remainder -> OK ID. The shell receives the remainder unchanged. A connection closing before LF creates no job. The provider net.h read_line returns partial EOF and truncated lines, so it is not used.
- Client converts ERR 2 into stdout UNKNOWN/rc2, ERR 1 NOT FINISHED into stderr; an unavailable connection is rc3. DONE 3 is a successful status request, so client rc0.
- Binary fetch: DATA n followed by n bytes, read_exact and write_all, never strlen on data.
- Live task: explain/modify CHUNK in common.h (keep hex within LINE); or send a split request using Bash /dev/tcp:
  `exec 7<>/dev/tcp/127.0.0.1/5000; printf 'SUBMIT 10 0 echo ' >&7; printf 'hi\n' >&7; read -r -u 7 reply; echo "$reply"; exec 7>&-`.

## 2. Scheduler and policy
Files: src/scheduler.c, jobs.c, server.c worker_message.
- choose_next_locked scans only QUEUED; effective_priority = priority + waited/5, tie by smaller ID. RUNNING commit and busy++ happen under mutex; other handlers cannot dispatch same job. CANCEL is handled before dispatch.
- Live task: use JOB_POLICY=fifo or modify comparator to make shortest timeout first; show why indefinite waiting is possible without aging. Run tests/aging_trace.sh for a real 50-second wait, or use synthetic timestamp assertions in extra_checks.sh.

## 3. Worker and limits
Files: src/worker.c, worker_job.c.
- run_job alone calls fork; child setpgid, dup2 output fd to stdout/stderr, stdin /dev/null, restore signals, execl /bin/sh -c. Parent setpgid again, then tracks slot deadline on CLOCK_MONOTONIC.
- kill_job sends SIGKILL to negative PGID and records first kill reason. reap_jobs owns waitpid(-1,WNOHANG); WIFEXITED means actual code, WIFSIGNALED plus reason maps to TIMEOUT/CANCELLED/SIGNAL.
- subreaper adopts orphan descendants; DRAINING waits until original PGID disappears. READY reports; local slot clears only after REPORT_END OK. Explain why K counts LIVE + DRAINING + READY.
- Live task: issue sleep 30 & wait and cancel; inspect PID/PPID/PGID by `ps -o pid,ppid,pgid,stat,comm --ppid "$WPID"`; explain K=1 vs K=3. Use only the demonstrated job's group ID for direct signals.

## 4. Durability and recovery
Files: src/jobs.c, storage.c, server.c.
- prepare validates and allocates before journal_append; apply is the only state change; commit_locked appends+fsync, applies, broadcasts. No journal append on replay. jobs_open trims torn tail, replays, returns RUNNING to QUEUED and preserves max ID.
- output_temp/finish write and fsync temp, close, rename, fsync directory; then REPORT_END commits final state. Queued cancel creates empty durable output. Cancel of running job waits using CV in a while loop rather than acknowledging the request immediately.
- Explain crash boundaries and why printf X >> counter.txt can run twice. Kill server only in separate test directory; inspect journal and show same IDs after restart. Do not use kill -9 on unrelated processes.
- Live task: submit while worker absent, cancel then fetch zero bytes; start worker, cancel a running job, check journal after reaping.

## 5. Operations and report
Files: Makefile, diagrams, report.pdf, README.md.
- Explain make target dependencies and -pthread; clean only removes executables. Show make on clean checkout and cmp the supplied journal.h against the original. Report contains actual logs and explicit pending checks.
- Live task: demonstrate two real IPs with ip a and use the actual server address. Show git log -1 and the upload archive from HEAD. Never backdate or create fake student commits.

## 6. Testing and load
Files: tests/selfcheck.sh, extra_checks.sh, recovery_checks.sh, aging_trace.sh.
- Explain role of disposable directory, exact output comparisons, status poll deadlines, eight client processes, /proc fd counts, ps and pgrep. The script uses exact matching, never broad pkill.
- Live task: run the 13 rows, describe the unbound Bash variable failure and correction. Show binary cmp and lost worker simulation. Check every actual run's log rather than claiming inferred passes.
- Distinguish intentional historical table growth from leak; descriptors and reaping measured, sanitizer (if supported) separate.
