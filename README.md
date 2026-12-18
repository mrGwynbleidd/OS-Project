# SOC3010 Operating Systems — Team 6
Inha University in Tashkent · Fall 2026

**Team leader:** Shaxriyor. **Members:** Shaxriyor, Behruz, Jahongir, Emil, Alibek, Bobur.

The team has not yet assigned the six component owners. Fill the owner column with the agreed names before making the first commit of the real team repository and update the same table in report.pdf. The leader must own one component. No student contributions or history are asserted by this working snapshot.

| Component | Owner (pending) | Main files |
|---|---|---|
| Protocol and client | Pending assignment | src/common.c, protocol.c, client.c, server.c (framing/connection) |
| Scheduler and policy | Pending assignment | src/scheduler.c, server.c (POLL) |
| Worker and limits | Pending assignment | src/worker.c, worker_job.c |
| Durability and recovery | Pending assignment | src/jobs.c, storage.c, server.c (commit/cancel) |
| Operations and report | Pending assignment | Makefile, README.md, report.pdf, diagrams |
| Testing and load | Pending assignment | tests/*.sh |

## Build and run
On Ubuntu 22.04 or 24.04, with build-essential installed:
```sh
make clean
make
./server 5000
# On a second Ubuntu machine, replace HOST with the server's non-loopback IPv4 address:
./worker HOST 5000 3
# On either machine:
./client HOST 5000 submit 'echo hello' 10
./client HOST 5000 status T6-1
./client HOST 5000 fetch T6-1
./client HOST 5000 cancel T6-1
```
The first submit in a new directory is T6-1. Use the ID actually printed by submit in later commands. K defaults to 1 (maximum 64). Command timeout is a positive integer in seconds; priority is optional 0–9 (default 0).
Server and worker print events, client prints only the specified reply. Fetch outputs bytes unchanged. Stop with Ctrl+C or SIGTERM; make clean removes only the three binaries. To start a separate fresh test, use an empty working directory rather than deleting a live journal.

## Architecture
A main listener accepts TCP; one detached pthread owns each connection. The mutex serializes job table operations, slot reservations and journal commits. Each worker uses a single loop to manage up to K child process groups. A worker's output temporary file is unlinked immediately, captures stdout + stderr, then transfers hex chunks to the server. A job is final only after durable output and a journal append; fetch reads the server file. Each worker uses Linux child subreaper and waits for its original process group to disappear before reporting.

Policy: priority + floor(wait seconds / 5), unbounded aging, FIFO tie by ID; no preemption. For a live comparison stop the server gracefully and restart with `JOB_POLICY=fifo ./server 5000` and reconnect workers. K is chosen at worker startup; stop and restart one worker with another K to change capacity, other workers can remain connected.

## Verification
Run in an isolated VM, with no unrelated processes named sleep 100, sleep 30, sleep 3 or sleep 2, and available ports 5000, 15061, 15062, 15063, 15065:
```sh
make clean && make
bash tests/selfcheck.sh
bash tests/extra_checks.sh
bash tests/recovery_checks.sh
bash tests/aging_trace.sh
bash tests/concurrency_checks.sh
```
Test scripts keep evidence in disposable directories and print their paths. The original selfcheck was corrected for case-sensitive startup text and Bash's unbound-variable error; teacher assertions and deadlines are preserved. The local tests were run on Debian 13; repeat on the two target Ubuntu machines. Do not treat localhost as the two-machine demo. See docs/DEMO_AND_REPORT.md for the fair and docs/OWNERS_GUIDE.md for live code explanation.
 
## Two-machine demo (required, pending)
Connect both Ubuntu machines/VMs to a reachable private LAN. Run `ip a` on each and share both screens. Server machine A: `./server 5000`. Worker machine B: `./worker ACTUAL_SERVER_IP 5000 1`. From either machine use the actual IP in the client commands. Demonstrate echo, status and fetch, then submit `sleep 4; echo recovered` with timeout 20 and an additional queued job. Confirm RUNNING/QUEUED, kill **only the actual server PID** with -9, stop the old worker with TERM if alive, restart both from the same server working directory and verify the original IDs, final status and fetch. The full terminal sequence is in docs/DEMO_AND_REPORT.md. 

## Failure model and limits
The job runner executes trusted shell commands with the worker user's permissions; use a private classroom network and a non-root account. No authentication or production sandbox. Job commands deliberately escaping their process group with setsid/daemonization cannot be guaranteed to terminate; abrupt SIGKILL of a worker cannot run its cleanup, so a controller/VM may need to clean its orphaned processes. On lost TCP session unconfirmed assignments are requeued; duplicate execution may occur. No exactly-once guarantee. The stored table grows with accepted jobs because all IDs must remain queryable. The worker uses bounded TCP requests and graceful TERM cleanup; a blocked kernel/device is outside hard real-time guarantees.

## Repository and upload
Real team repository/branch not yet created. Assign owners, edit README and report together, and make truthful commits with each student's own Git identity. Verify `git status --short`, `git log -1`, build/test the actual commit on Ubuntu, then run `git archive --format=zip -o ../SOC3010_T6.zip HEAD`. Submit that ZIP, the repository URL and report.pdf (maximum 4 pages) on eClass by 18 December 2026, 23:59. Do not upload this preliminary owner-pending snapshot as the final submission.
