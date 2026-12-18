# SOC3010 Operating Systems – Term Project

## Team 6

**Team leader:** Shaxriyor

| Component | Owner | Files |
| --- | --- | --- |
| Protocol and client | Behruz | `src/client.c`, `src/protocol.c`, `src/protocol.h` |
| Scheduler and policy | Emil | `src/scheduler.c`, `src/scheduler.h`, `src/worker.c` |
| Worker and limits | Alibek | `src/worker_job.c`, `src/worker_job.h` |
| Durability and recovery | Shaxriyor | `src/server.c`, `src/jobs.c`, `src/jobs.h`, `report.pdf`, `diagrams/`, `docs/` |
| Storage and build | Jahongir | `src/storage.c`, `src/storage.h`, `Makefile`, `README.md`, `.gitignore` |
| Common functions and testing | Bobur | `src/common.c`, `src/common.h`, `tests/` |

The course-provided `src/net.h` and `src/journal.h` are unchanged.

## Project overview

Our project is a job runner written in C. It consists of three programs:

- **Server:** receives client requests, keeps the job table, schedules jobs and stores their results.
- **Worker:** runs jobs using `fork()` and `exec()`, captures their output, enforces time limits and reaps child processes using `waitpid()`.
- **Client:** submits jobs, checks their status, cancels them and retrieves their output.

The programs communicate over TCP. Each job has a unique ID in the form `T6-1`, `T6-2`, and so on.

The server uses nonpreemptive priority scheduling with aging. A waiting job gains one priority point every five seconds. The highest effective priority is selected first; equal scores are resolved using the smaller job ID.

The server saves job records in `jobs.log` and job output in `out/`. On restart, it restores the job table from the journal. Jobs that were running at the time of a crash are queued again. A recovered job may therefore execute more than once.

## Build

Requirements: Ubuntu 22.04 or 24.04, GCC, Make and the standard Linux libraries.

```bash
sudo apt update
sudo apt install build-essential
make
```

The build produces `server`, `worker` and `client` in the repository root.

```bash
make clean
```

## Usage

Server:

```bash
./server 5000
```

Worker:

```bash
./worker SERVER_IP 5000 1
```

`SERVER_IP` is the reachable address of the server. The last argument is the maximum number of concurrent jobs per worker (`K`, default: 1).

Client:

```bash
./client SERVER_IP 5000 submit 'echo hello' 10
./client SERVER_IP 5000 status T6-1
./client SERVER_IP 5000 fetch T6-1
./client SERVER_IP 5000 submit 'echo priority' 10 5
./client SERVER_IP 5000 cancel T6-2
```

The job IDs shown above are examples. A submitted job returns its actual ID. The timeout is given in seconds; priority is optional (0–9, default: 0).

### Job states

| State | Meaning |
| --- | --- |
| `QUEUED` | Waiting for a worker |
| `RUNNING` | Assigned to a worker |
| `DONE code` | Finished with an exit code |
| `KILLED TIMEOUT` | Exceeded its time limit |
| `KILLED SIGNAL n` | Terminated by a signal |
| `CANCELLED` | Cancelled by the client |

`Ctrl+C` or `SIGTERM` stops the programs. The server's journal and output files are relative to its working directory, so restarting from the same directory preserves its stored job records.

## Test results

The source and automated tests were verified locally on Debian 13 using TCP loopback (source commit `abcfd91`).

| Test | Result |
| --- | --- |
| Clean build | PASS, no compiler warnings |
| `tests/selfcheck.sh` | 13/13 PASS |
| `tests/extra_checks.sh` | 13/13 PASS |
| `tests/recovery_checks.sh` | 4/4 PASS |
| `tests/aging_trace.sh` | 1/1 PASS |
| `tests/concurrency_checks.sh` | 2/2 PASS |

All 33 automated checks passed. They cover job management, concurrent clients and workers, output retrieval, timeout, cancellation, process cleanup, scheduling and recovery after server failure. The file-descriptor counts remained stable after load testing: server 6 → 6; worker 4 → 4.

Test commands (isolated Linux environment):

```bash
make clean && make
bash tests/selfcheck.sh
bash tests/extra_checks.sh
bash tests/recovery_checks.sh
bash tests/aging_trace.sh
bash tests/concurrency_checks.sh
```

## Repository

- `src/` – C source and header files.
- `tests/` – automated tests.
- `diagrams/` – project diagrams.
- `docs/` – design and protocol documentation.
- [report.pdf](report.pdf) – project report.

`jobs.log`, `out/` and compiled executables are excluded from Git. The project is intended for a trusted private network; submitted commands run with the worker user's permissions.
