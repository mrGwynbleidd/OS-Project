# SOC3010 • Term Project • Team 6
## Техническая спецификация | 16 декабря 2026
Это план до реализации, не готовый report.pdf и не утверждение о пройденных тестах. Шесть участников, шесть компонентов; имена и лидер пока не указаны.

## 1. Требования профессора
- Details 1 §2–5: Ubuntu 22.04/24.04, C, build-essential, TCP, три executable в корне (server, worker, client), make и make clean. Shell только для glue/test scripts. Job IDs T6-1, T6-2… Собственная политика, кроме FIFO рекомендуется более содержательная. K (default 1), отдельные workers, конкурентные ≥8 клиентов. Zero zombies, zero descriptor leaks, SIGTERM ≤2s. Все 12 rows из §5.4.
- Details 2 §1–4: отменяет twist cards. jobs.log, supplied journal.h unchanged, write before answer, output сохраняется на server до final state, restore всех accepted IDs, RUNNING → QUEUED на restart, row 13. Worker можно перезапускать вручную. Exactly-once НЕ требуется.
- Details 2 §5–8: report.pdf в корне, ≤4 страницы, шесть точных headings; online fair 21–25 декабря, 10 минут, 1–2 минуты demo и code questions. Две физические машины ИЛИ две VM; экран каждой, ip a, non-loopback address. Один host с двумя process — ноль за проект. Upload: 18 декабря 2026 23:59; booking 14–18 декабря; timetable 19 декабря. Камеры включены. Repository URL + ZIP того же commit + report.pdf; later updates не учитываются.
- Не добавлять GUI, БД, Docker, web API, MLFQ, автоматический reconnect как prerequisites. Задача должна работать через терминал без сторонних пакетов. Участники объясняют и меняют код сами.

## 2. Архитектура (выбранное решение)
Server: один process, main слушает TCP на всех interfaces. Каждый accepted socket получает detached pthread. Первое полное сообщение определяет роль: клиент с одной операцией либо постоянная worker session. Все threads разделяют job table, worker registry и journal FD. Один mutex защищает эти данные, condition variable сигнализирует о state changes/handler completion. Не fork-per-client: heap копируется при fork, IPC усложнит единую очередь. Основа server_thread_echo.c и thread.h (лекции 16–17), pool_cv.c (18–19). Для ошибок creation/detach и graceful shutdown применять pthread_create/detach напрямую, а не demo-helper, вызывающий exit.

Worker: один управляющий процесс (без pthread), K local job slots; каждый job — child shell в своей process group. Только worker вызывает fork/exec/kill/waitpid. Один loop: reap, deadline, cancel, report, запросить новые jobs, timed wait (~100 ms). Конкурентное выполнение задаётся K, не блокирующим wait. Это проще, чем K threads with fork и конкурирующий reaper. Slide 20 event-based concurrency и server_loop.c показывают идею обслуживания событий без блокирующего долгого handler.

Client: короткоживущая CLI-программа, один request и один reply. Worker сам открывает постоянный TCP к тому же listening port; server не знает IP worker заранее и не открывает новые sockets к нему. Server решает policy при каждом worker POLL. Worker не выбирает job самостоятельно.

Storage: jobs.log и out/ID.out на сервере. Worker выводит stdout AND stderr в один временный regular file через dup2. Details 1 §4.1 явно разрешает pipe или file; file проще: parent не блокируется в wait из-за full pipe. Захватывать и stderr (row 3 ls /nonexistent). Output отправляется server до terminal state; fetch работает после отключения worker. Temp file mkstemp, unlink после open, FD держит inode (Slide 25 ghost.c). No database.

Предполагается доверенная локальная учебная сеть: job runner исполняет shell commands с правами worker. Не root, не internet-facing, не production security sandbox. Специально запущенные daemon/setsid процессы могут выйти из process group; это ограничение описать честно. Обычные shell children, включая sleep, должны прекращаться вместе с group.

Диаграммы в diagrams: architecture (deployment), modules, use_cases, job_state, interaction (communication), activity, recovery.

## 3. Внешний интерфейс — точный контракт

    make
    ./server 5000
    ./worker 192.168.1.23 5000 1
    ./client 192.168.1.23 5000 submit "echo hello" 10
    ./client 192.168.1.23 5000 status T6-1
    ./client 192.168.1.23 5000 fetch T6-1
    ./client 192.168.1.23 5000 cancel T6-1

Server stdout startup: server: listening on port 5000
Worker stdout startup: worker: connected to 192.168.1.23:5000, K=1
Адрес пример, заменить фактическим. Последующие server/worker log events line-buffered. Client stdout — только контракт, diagnostics в stderr.

| Verb/condition | stdout | stderr | client exit |
|---|---|---|---:|
| submit "command" timeout [priority] | T6-1 | | 0 |
| status queued/running | T6-1 QUEUED / T6-1 RUNNING | | 0 |
| status normal exit 3 | T6-1 DONE 3 | | 0 |
| status timeout | T6-1 KILLED TIMEOUT | | 0 |
| status external signal 9 | T6-1 KILLED SIGNAL 9 | | 0 |
| status cancelled | T6-1 CANCELLED | | 0 |
| cancel queued/running (confirmed) | T6-1 CANCELLED | | 0 |
| cancel terminal | T6-1 ALREADY FINISHED | | 1 |
| fetch terminal | exact output bytes ONLY | | 0 |
| fetch unfinished | пусто | T6-1 NOT FINISHED | 1 |
| status/cancel/fetch unknown | T6-99999 UNKNOWN | | 2 |
| cannot connect | пусто | client: cannot connect to <host>:<port> (placeholders, no extra words) | 3 |
| invalid argv / I/O failure | пусто | short error | 1 (выбрано для неописанных ошибок) |

Коды exit status client и job — разные! status DONE 3 всё равно client exits 0. Timeout целое ≥1, optional priority целое 0–9, default 0; K default 1 (предлагаемый sane upper limit 64, можно изменить без изменения CLI; профессор лимит не дал). Port 1–65535. strtol/strtoull + errno, endptr, range, strict tokens. Max command 3500 bytes, reject LF/CR/NUL; journal line <4096 bytes. Не split command самостоятельно: передать исходный argv в shell.

## 4. Wire protocol v1 — один TCP, два типа sessions
Контрольные сообщения завершаются LF; TCP — stream, one write ≠ one read. Парсер принимает только полную строку; partial EOF/overlong line → reject/close, не создавать job. write_all / read_exact / read_full_line с EINTR, partial I/O, timeouts. Command = остаток после фиксированных параметров, сохранять пробелы, quotes, pipes. Header <=4095 bytes.

### Client → server
| Request | Response (one header line) |
|---|---|
| SUBMIT timeout priority command | OK id |
| STATUS id | OK id state [detail] |
| CANCEL id | OK id CANCELLED / ERR 1 id ALREADY FINISHED |
| FETCH id | DATA n followed by exactly n raw bytes; ERR 1 id NOT FINISHED |
| any unknown id | ERR 2 id UNKNOWN |
| malformed | ERR 1 BAD REQUEST |
| failed storage | ERR 1 STORAGE ERROR или close при fatal journal error |

Client преобразует wire header в точный CLI. DATA n: n = unsigned bytes; n=0 valid; не добавлять newline, не strlen. Copy exactly n bytes to stdout, premature EOF → error. Client closes after one answer. Если killed mid-submit до LF — no job. Если полная строка commit, но client умер до ответа, job существует; retry submit может создать другой job.

### Worker → server (одна synchronous request-response session)
| Request | Reply | Смысл |
|---|---|---|
| HELLO K | OK WORKER wid | capacity регистрация |
| POLL | RUN id timeout priority command | выбор server при free slot; journal RUNNING before reply |
| POLL | CANCEL id | pending cancel для данной session (одно уведомление) |
| POLL | IDLE | нет jobs/slots/cancel |
| REPORT_BEGIN id DONE code size | OK | normal result |
| REPORT_BEGIN id KILLED TIMEOUT size | OK | timeout result |
| REPORT_BEGIN id KILLED SIGNAL sig size | OK | external/shutdown signal |
| REPORT_BEGIN id CANCELLED size | OK | confirmed cancellation |
| REPORT_DATA id hex | OK | максимум 1536 raw bytes в hex per line; strict hex decode |
| REPORT_END id | OK | verify total bytes, durable output, journal final state, release slot |
| BYE | OK | worker закончил/ушёл |
| invalid/stale report | ERR 1 BAD REPORT | reject; close session on protocol violation |

Control line one message per LF. Hex chunk chosen instead of binary REPORT body: Details 1 говорит one line per message except fetch, hex preserves NUL/newline and arbitrary bytes. Для size=0 DATA не нужен. Server handler stores chunks into temp file, validates assignment and size; only final REPORT_END commits. Max chunk buffer fixed; не загружать весь файл в RAM. При большом output interleave REPORT_DATA chunks with timer/reaper/POLL, no unbounded network waiting. У каждого FD один owner reader/writer: worker handler единственный, кто пишет этому worker socket; client handler только ставит cancel_pending. POLL при full capacity всё ещё может отдать CANCEL. Idle wait ~100 ms, не busy-wait. Если свободно несколько slots, можно сделать несколько POLL подряд (bounded by K) и снова tick. Server prioritizes CANCEL then RUN. ACK on REPORT_END is durable, cannot release slot before.

Disconnect: worker kills/reaps own jobs and exits if server gone. Server final committed records сохраняются; незавершённые assignments requeue. No fake ACK; no false claim job killed remotely. При сетевом partition возможно повторное выполнение, это не exactly-once. Дополнительные error replies не изменяют обязательные rows.

## 5. Модель данных и state machine
- Job: unsigned sequence/id T6-n; owned command string; timeout; priority; submitted_at (epoch seconds); enum State; exit_code / signal / reason; runtime assigned wid; cancel_pending/cancel_sent; next pointer. Stable job records: удерживаются до server exit, поскольку все IDs должны отвечать status. Освобождать records/commands при shutdown. Рост job table от новых jobs ожидаемый, а не memory leak.
- WorkerSession: wid, fd, capacity, busy, alive, report temp context. free = capacity - busy; 0 ≤ busy ≤ capacity. Серверный slot зарезервирован с RUNNING до terminal commit / requeue. Не освобождать при отправке CANCEL.
- LocalSlot: id, pid, pgid, output_fd, deadline, reason NONE/TIMEOUT/CANCEL/SHUTDOWN, raw wait status, phase EMPTY/RUNNING/REPORTING, output transfer offset. REPORTING занимает slot до final ACK; worker never runs more than K.
- Один mutex job/worker table: choose+reserve+commit atomic. ID allocate under same mutex; next_id = largest valid replayed seq + 1, handle overflow. No job->state assignment outside apply().
- 5 external states: QUEUED, RUNNING, DONE, KILLED, CANCELLED; KILLED variants TIMEOUT / SIGNAL n. Pending cancel purely internal. Terminal is immutable. RUNNING → QUEUED on restart/worker loss. QUEUED → CANCELLED does not create child. Queue is filter of table by state, no duplicate queue nodes.

Invariants: unique ID; RUNNING assigned to exactly one live session while normal; count assignments == busy; terminal immutable; every accepted state durable before visibility; terminal output exists; no duplicate dispatch; no stale report updates; state changes serialized.

## 6. Scheduler: priority with aging
Base priority 0–9, default 0. Effective = priority + floor(max(0, now - submitted_at)/5). Aging quantum 5s chosen; effective unbounded (not clipped to 9); tie smallest seq (FIFO). Nonpreemptive; only queued jobs compete. Monotonic clock for elapsed job timeout; persisted epoch time for aging across restart, clamp negative age, avoid overflow. Preserve original submitted_at for recovered jobs. If jobs eventually release slots, old jobs eventually outrank new high-priority submissions; no guarantee without workers. FIFO if equal priority. Separate scheduler.c choose_next_locked(table, now, policy); optional environment JOB_POLICY=fifo/priority for live switch, default aging, no extra required CLI flags. Can demonstrate code change by replacing comparator.

POLL handler under mutex: find pending cancel for this worker (mark sent, no release); else if busy < K, select best QUEUED, journal RUNNING, apply+reserve slot, snapshot RUN reply. Unlock before network send. If socket fails, cleanup this session once, requeue unconfirmed jobs, release reservations. Two workers cannot select same job because check+use is atomic.

Real trace to collect: with no worker, submit L(priority0), H(9), M(4); start K=1 worker immediately → H,M,L (assuming no long wait in setup). Aging trace: L queued for >45s, then H9; start worker, L wins due age/sequence. Unit test synthetic now to avoid 45s wait; report real log with base/effective and dispatch order. Do not invent log.

## 7. Worker execution, signals, cleanup
Single run_job() function performs fork. Parent creates mkstemp file, unlinks name immediately, retains open FD; child and parent share open file description. FD_CLOEXEC on worker socket and unrelated slots. Child:
1. setpgid(0,0) (each job separate group); parent also setpgid(pid,pid) immediately to close race. EACCES after exec can be okay if group is already correct; handle ESRCH/rapid exit, never signal invalid PGID.
2. dup2(outfd, STDOUT_FILENO), dup2(outfd, STDERR_FILENO); redirect stdin from /dev/null; close original and all unrelated FDs. Never accidentally close fd 1/2 after duplication.
3. Restore default dispositions/unmask relevant SIGTERM/SIGINT/SIGPIPE/SIGCHLD. execl("/bin/sh", "sh", "-c", command, (char*)NULL). If exec fails, diagnostic to redirected stderr and _exit(127), not exit() (inherited stdio).
4. Parent saves pid/pgid and deadline=monotonic_now+timeout; no wait before starting other jobs. Fork failure: no fake DONE 0, diagnostic and reported nonzero failure or explicit recovery; don't leave reserved slot forever.

Main loop: first check stopping flag; reap any completed children using while((pid=waitpid(-1,&status,WNOHANG))>0); map PID to LocalSlot. 0 means live children; -1/EINTR retry; ECHILD normal when no children. Do not consume status if waitpid did not return PID. Timeout/cancel/shutdown call kill(-pgid,SIGKILL), not kill(pid): shell and ordinary descendants in group. Validate pgid>0 assigned to this slot. First confirmed kill reason latch; natural finish may win race (reap first), do not overwrite terminal. Kill ESRCH means recheck reap, not false cancellation. Reap all child processes; kill remaining original-group background processes best-effort before reporting, no signal sent after slot ID/PGID cleared. Deliberate setsid/daemon escape not guaranteed (document boundary).

Exit mapping: WIFEXITED→DONE WEXITSTATUS incl 2/3/127; WIFSIGNALED→reason TIMEOUT: KILLED TIMEOUT; CANCEL: CANCELLED; SHUTDOWN: KILLED SIGNAL 9; otherwise KILLED SIGNAL WTERMSIG. Shell may return ordinary 143; if WIFEXITED, DONE 143, don't infer signal solely from 128+n. Job timers start at actual run, not submission; alarm() cannot support concurrent K deadlines. Use CLOCK_MONOTONIC. After reap and group cleanup, fstat+lseek to start file, report bytes, close FD only after ACK or loss. Release local slot after terminal ACK. On connection loss, terminate/reap remaining slots then close all.

If pipe chosen instead, must drain concurrently while child runs, close unused ends, dup2 stdout+stderr, read EOF only after all write ends closed, never wait first if pipe can fill. File is permitted and avoids pipe deadlock; use only one real output design.

## 8. Synchronization and shutdown
- sigaction(SIGTERM/SIGINT) only volatile sig_atomic_t stop flag; no printf, malloc/free, mutex, journal, sleep or complex cleanup inside handler. Main loops check flag using bounded poll. SIGKILL cannot be handled.
- SIGCHLD optional: professor accepts waitpid known children or WNOHANG loop. Worker periodic reaper is sole waitpid owner, no competition with handler. If signal flag added, still drain all waitpid completions (signals coalesce). Never ignore SIGCHLD, would lose status.
- SIGPIPE ignore or MSG_NOSIGNAL; check EPIPE/read=0 instead of crashing; restore default in exec child.
- Server main poll listening FD with short timeout; direct accept with EINTR handling, not net.h server_accept that exits on error. Use professor net.h server_listen (SO_REUSEADDR, INADDR_ANY). net.h client_connect exits on connect failure with wrong CLI code: either custom safe connect helper or adapt wrapper separately; do not silently reuse broken contract. Provided net.h remains unmodified as reference. Strict read_full_line wrapper needed: net.h read_line accepts partial EOF/truncated lines; not enough.
- Thread context owns heap copied FD; no pointer to loop variable. Detached pthreads, register active and FD before start (rollback if pthread_create fails); worker session thread owns FD and closes once. Main marks closing, closes listening FD, broadcasts CV, calls shutdown(SHUT_RDWR) on registered accepted sockets under registry lock (not cross-thread close); handlers wake, remove registry entries, close own FD, decrement active. Main waits while(active>0) with timed CV, frees table only after handlers left. Stop line normal context. Deadline ≤2s in normal environment; bounded emergency exit if disk/kernel hangs, preserve WAL order. No deadlock by joining silent handler before socket shutdown.
- Worker SIGTERM: stop new POLL dispatch, immediately SIGKILL each active group, reap all, report KILLED SIGNAL 9 for shutdown-caused jobs; finish or skip pending report within a single <2s total budget, then BYE if possible; server unreachable still close/exit. Prioritize small terminal reports; if impossible to transmit huge output during deadline, log unsent report and do not claim terminal ACK. Row12 sleep has small output and MUST pass. On EOF server killed, worker may itself exit after cleanup; test/demo tolerate it before explicit SIGTERM. No infinite auto-reconnect.
- One shared mutex: unique job IDs, choose/reserve/report/commit/replay ordering. Network I/O, child wait, bulk output copy outside lock; journal append+fsync deliberately under lock. Use snapshots for reply, not mutable pointer after unlock. Predicate while loop for CV; change state first, broadcast after. Avoid circular wait, no nested locks; no busy spin/trylock livelock. CV wait releases mutex. Worker uses timed waits. Idle handler with no newline can wait 15s (chosen; test silent 10s independent); worker communication waits bounded by its timer/shutdown budget, check stop between partial I/O.

Cancel:
- QUEUED: create empty output, journal CANCELLED, apply then reply.
- RUNNING: set cancel_pending under mutex, worker gets CANCEL on POLL. Client handler waits while job not terminal && session alive && !closing (CV releases mutex, ~3s absolute timeout). Only after worker confirms kill+reap, output saved, terminal journalled → CANCELLED ack. If natural completion won, ALREADY FINISHED. If worker loss before confirmation, requeue and return ERR 1 WORKER LOST; don't falsely claim old process killed. On timeout reply error (later cancellation may complete). Repeated cancel after terminal → ALREADY FINISHED, client 1. Already waiting overlapping requests may both observe CANCELLED. Pending cancel not accepted durable state until reply.
- Unexpected worker disconnect server stays alive: remove worker session and journal RUNNING→QUEUED only for still-assigned jobs; server never fabricates signal 9. At-least-once risk documented. Graceful BYE should have no assignments.

## 9. Durability, replay and crash consistency
Use journal.h exactly as supplied. Copy into src/, include in server. Do not use -std=c99 (Details 2). journal_open truncates torn last non-LF line; O_APPEND. journal_append requires one nonempty line <=4095 bytes, adds LF, one write + fsync. On -1, fail closed: no success reply, stop accepting new writes, do not continue appending after partial write (could concatenate invalid tail). All state mutation in apply(line): parse/validate, mutate table, no journal I/O. commit_locked(line) = fully validate/preallocate required memory → journal_append → apply → broadcast. apply after append must not fail due to allocation; on unexpected failure stop server, replay from disk. Invalid replay lines skip/log per Details 2; validate fields/state transitions, avoid partial mutation. If journal read permission/I/O error (not absent file), fail startup instead of empty table. Supplied header limitation read errors: check open/read conditions around it; do not edit header.

Proposed text:

    SUBMIT T6-17 10 0 1790000000 echo hello
    STATE T6-17 RUNNING
    STATE T6-17 DONE 0
    STATE T6-18 KILLED TIMEOUT
    STATE T6-19 KILLED SIGNAL 9
    STATE T6-20 CANCELLED
    STATE T6-21 QUEUED

SUBMIT adds QUEUED job, includes timestamp for policy. Unique ID from max SUBMIT sequence. At restart open journal for append (trims torn tail), open reader, apply lines from top, close reader, for each formerly RUNNING append STATE ... QUEUED via normal commit before listening. Runtime workers/slots are empty. Preserve QUEUED, terminal, IDs; no fresh ID for retried job. Leave completed output files intact. Temp files from incomplete reports remove on startup, safe generated names only; terminal missing output treated as storage fault, never invent empty result. If jobs.log manually deleted for row13, old output files are not authoritative; use clean test dir (or isolate/remove out/ before test) and replace outputs via new temp+rename for re-used new-test IDs only.

Result persistence:
- Server receives report chunks to out/ID.tmp.SESSION (exclusive creation, safe filenames; no path traversal). Validate claimed size, assignment, status; count exact decoded bytes.
- fsync temp output FD, close, rename to out/ID.out, optionally fsync directory (recommended for power-cut durability). Then under mutex revalidate job/assignment, append terminal STATE, apply, decrement busy, wake cancel waiters, release lock, ACK. Job state remains RUNNING until final commit. For queued cancel use same empty output path.
- Crash before output rename: replay RUNNING requeue. After rename before terminal commit: replay RUNNING and overwrite uncommitted output on rerun. After terminal journal commit before ACK: replay final with output. Do not delete or overwrite terminal file. Fetch only terminal jobs, open file per request (close afterwards).
- kill -9 kills process not OS; OS cache may still flush. fsync waits for storage (storage subsystem assumptions apply); directory sync on newly created journal/out and rename recommended. No exactly-once semantics: e.g. printf X >> counter.txt executed twice may append twice, so avoid non-idempotent command or design external idempotency (out of scope). Example is deterministic and non-destructive.

## 10. Source modules / ownership (Team 6)
Keep small .c/.h; no framework or code generation at runtime.

    Makefile
    README.md              team 6, leader & 6 owners, commands
    .gitignore             server worker client *.o jobs.log out/ test artifacts
    src/
      net.h journal.h     professor originals (journal unchanged mandatory)
      common.h common.c   args, constants, read/write framing, network helpers
      client.c            exact CLI (owner 1)
      protocol.h protocol.c  parser/serializer (owner 1)
      server.c            accept/session lifecycle (owners 1/4 agreed)
      scheduler.h scheduler.c  comparator, slot dispatch (owner 2)
      worker.c worker_job.h worker_job.c  loop/fork/reap/kill/output (owner 3)
      jobs.h jobs.c       single state machine, table, cancel, replay/commit (owner 4)
      storage.h storage.c durable result files (owner 4)
    tests/selfcheck.sh    13 official rows (owner 6)
    tests/extra_checks.sh / unit scheduler test (owner 6)
    docs/protocol.md docs/diagrams/ docs/demo.md  (owner 5)
    report.pdf            final ONLY after real traces (owner 5)

| Component per Details 1 | Ownership placeholder | Required live explanation |
|---|---|---|
| Protocol and client | Member 1 TBD | partial submit, split TCP, stderr and exit code |
| Scheduler and policy | Member 2 TBD | choose+reserve, aging, priority trace, switch FIFO |
| Worker and limits | Member 3 TBD | setpgid, kill(-pgid), waitpid, dup2, K, exit mapping |
| Durability and recovery | Member 4 TBD | commit/apply, fsync, replay, cancel, lost worker |
| Operations and report | Member 5 TBD | Makefile, git clone/build, report real trace |
| Testing and load | Member 6 TBD | parallel clients, FD count, zombie/timeout test |

Team leader = one of 6 (TBD), still owns a component. First commit README names real members and components; do not fabricate dates or history. If first commit exists, don't rewrite history merely to simulate compliance. Build shared API branches after protocol fixed. Document naming and locks. Use simple understandable English comments explaining why a step is required, no bloated comments.

## 11. Integration sequence / Definition of Done
1. Confirm actual names/leader, repo/branch status, team 6. Commit README owners, protocol, skeleton Makefile. Build on Ubuntu with gcc -Wall -Wextra -O2 -g -pthread, no -std=c99. Headers as dependencies; target all builds three names; clean deletes only build artifacts (not jobs.log/out). No external required dependencies.
2. TCP smoke test on two VMs, split message handling and exact CLI. Test unknown ID/connect failure.
3. Threaded server with common table + FIFO vertical slice, one worker K=1 shell exit+capture+status/fetch. Add journal skeleton from beginning (not retrofit).
4. Implement K, multiworkers, priority/aging comparator. Test K=1 vs K=3 and eight concurrent clients, silent client, duplicate ID.
5. Add cancellation/timeout, process groups, sole reaper, graceful TERM. Test status mapping and groups, FD count; no fake completion.
6. Add full replay, output commit, torn tail, lost worker and row13. Run crash tests at defined boundaries.
7. All official tests and extra tests in isolated directory at port 5000. Record evidence logs, compiler clean, sanitizer optional (ASan/UBSan and race tests where available; no sanitizer required in normal build). Use fresh clone Ubuntu 22.04/24.04, two networked machines. No outputs from tests tracked.
8. Fix observed failures, collect actual real trace, write 4-page report exactly headings in DEMO_AND_REPORT.md. Verify uploaded ZIP same commit, git log -1, read README. Practice every member's explanation. Do not call project complete until test results genuinely verified.

## 12. Lecture/sample cross-reference (implementation rationale)
| Lecture / supplied sample | Use |
|---|---|
| Slide 3 Process Signal, HW1 reaper | fork, waitpid, status macros, signals, zombies; one SIGCHLD can represent multiple children |
| Slide 6 Pipes and dup2, Slide 7 FIFO | parent/child FD closing; stream not message; full pipe deadlock; dup2 even with output file |
| Slide 10 Sockets, example_socket.zip/net.h | listen/accept/connect, same FD read/write, host/port; SO_REUSEADDR |
| Slide 11 Concurrent Servers, code.zip/server_fork.c | why serial server blocks; why fork model needs shared table |
| Slides 12–13, shelf.c/shelf_deadlock.c, stools.c | critical sections, semaphore, bounded resource count, wrong wait order; K as counting limit |
| Slides 14–15 rw_turnstile.c/philosophers_order.c/philosophers_putback.c | starvation, ordered locking, deadlock and livelock; choose single mutex |
| Slides 16–17, counter_mutex_t.c, pool_threads.c, shared_or_private.c, thread.h | shared heap, private stack, thread argument copy, join/detach |
| Slides 18–19, cv_while.c, pool_cv.c, bell_fixed.c | while predicates, signal vs broadcast, closing flag, lost wakeup |
| Slide 20 Concurrency Bugs, atomicity_fixed.c/order_fixed.c/two_keys_ordered.c/server_loop.c | check/use atomicity, scheduling order, four deadlock conditions, no circular lock graph; avoid slow event handler |
| Slides 21–24, maps_me.c, mistakes.c, give_back.c | process memory, malloc/free, ownership, no use-after-free/double-free; RSS can remain high without leak |
| Slide 25 Files, ghost.c, offsets.c | FD/open file descriptions, unlink lifetime, lseek, permissions, output files |
| Slide 26 make and the Journal, sync_cost.c, journal.h | write ahead, fsync cost, replay, Makefile tab/targets |
| Slide 22 Memory + Git | repo history and team participation |
| Slide 27 Containers, Bridged Network | two machines, bridged networking; Docker isn't required |

Supplied sources include examples intentionally buggy (bell_lost.c, cv_if.c, shelf_deadlock.c, barber_swapped.c, two_keys.c, mistakes.c). Learn from them; don't copy their bug. Some demo helpers call exit() on errors or don't join; production project needs lifecycle checks. Relevant lecture PDFs 3,6,10–27 were read; for other topics refer to earlier files. No .dot files found in uploaded ZIPs, so diagrams are new, editable Graphviz DOT files.

## 13. Key viva questions (answer in your own words)
- Why one JOB mutex? Atomic check+reserve, journal order, no nested lock order; no I/O under mutex except required append+fsync.
- Why cond_wait in while? Recheck predicate after wake; another thread may consume event; signal is not stored state.
- Why no zombie? waitpid drains all completed direct children; SIGCHLD coalesces; no second reaper.
- Why kill(-pid,9)? Negative PGID signals whole process group; kill(pid,9) only shell. Timeout/cancel reason separate from raw wait status.
- Why worker not threaded? K child processes concurrent, one parent event loop tracks deadlines and waitpid; avoids fork with locked mutex from another thread.
- Why stdout + stderr? ls error row 3; dup2 to same file. Why file instead pipe? Allowed and avoids full-pipe cycle, file persists while FD open even unlink.
- Why not read(fd,buf,size) once? TCP stream full LF only; binary fetch n bytes.
- Why fsync? write can reach OS cache only. Replay applies without writing; torn tail discarded. output persisted first.
- What happens if server dies after ACK? Accepted job in jobs.log; running queued and rerun, terminal preserved. Why exactly-once not guaranteed? External effect may occur before crash.
- What if professor kills worker? Graceful TERM: group kill, reap, terminal report. Abrupt SIGKILL/partition: server detects lost socket/requeues unconfirmed, no false final state. Cannot catch SIGKILL.
- Why FD count same? Close each handler FD, result file after fetch, temp after report, inherited child FDs; journal/listener/session baseline constant.
- Deadlock vs starvation vs livelock? Circular indefinite wait, one job never selected while others progress, and continual retries without progress. One lock and no network waits under it; aging; timed event loop prevent chosen patterns.
- Why no memory leak? Jobs intentionally retained for status; temporary report buffers, thread contexts, slots freed; show sanitizer, not only RSS.
- Why restart on same port? SO_REUSEADDR, listener closed; ensure no other process still listening.

## Implementation clarifications
- Details 1 §5.2 image table uses lowercase "listening"; the draft acceptance script is corrected to exactly match.
- Ubuntu Linux worker uses PR_SET_CHILD_SUBREAPER: when the shell dies, ordinary orphaned descendants are adopted, then reaped by the same waitpid loop. A slot cannot report until the process group is gone. This is required for reliable no-zombie/cancel ACK checks even in containers with a non-reaping PID 1. Deliberately escaped setsid descendants and abrupt worker SIGKILL are still outside the guarantee.
- Implemented worker RPC uses a total 500 ms per request/reply with a bounded stop-report window (0.8 s after observing shutdown), continuing to reap even if the network is unavailable.
- Server accepts nonblocking sockets with accept4 and logs client connections. Synthetic crash boundary checks use an isolated test directory, not grading/debug flags.
- The selfcheck wait_done local declarations are split: a Bash assignment in the same local declaration was evaluated before max existed under set -u. No teacher deadline or assertion changed.
- Real file-size-limit injection exposed a misleading perror message ("Success") on a short journal write, since the professor header can return -1 without setting errno. The server now names journal_append failure and terminates without ACK; the header is unchanged. Recovery re-run passed.
