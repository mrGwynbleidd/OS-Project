# SOC3010 Operating Systems: Term Project

## Team 6

**Team leader:** Shaxriyor

| Component | Owner | Assigned files |
| --- | --- | --- |
| Protocol and client | Behruz | `src/client.c`, `src/protocol.c`, `src/protocol.h` |
| Scheduler and policy | Emil | `src/scheduler.c`, `src/scheduler.h`, `src/worker.c` |
| Worker and limits | Alibek | `src/worker_job.c`, `src/worker_job.h` |
| Durability and recovery | Shaxriyor | `src/server.c`, `src/jobs.c`, `src/jobs.h`, `report.pdf`, `diagrams/`, `docs/` |
| Operations and report | Jahongir | `src/storage.c`, `src/storage.h`, `Makefile`, `README.md`, `.gitignore` |
| Testing and load | Bobur | `src/common.c`, `src/common.h`, `tests/` |

Shaxriyor prepares the final report; Jahongir coordinates the build and repository. The provided `src/net.h` and `src/journal.h` are shared reference files.

## Project

The project is a job runner written in C. A client sends a shell command to the server. The server stores the job and selects a worker. The worker runs the command, captures its output, enforces the time limit and reports the result to the server. Each job has an ID such as `T6-1`.

The server uses nonpreemptive priority scheduling with aging. A waiting job gains one priority point every five seconds; the highest effective priority is selected first. For equal scores, the job with the smaller ID is selected first.

The server saves job records in `jobs.log` and output files in `out/`, relative to the directory from which the server starts. After a server restart, it reads the journal and restores the job table. A job that was running is queued again and may run twice.

## Build

Use Ubuntu 22.04 or 24.04 and install `build-essential`. From the repository root:

```bash
sudo apt update
sudo apt install build-essential
make clean
make
```

This builds `server`, `worker` and `client` in the repository root.

## Run

Start the server on the server machine, from the repository root:

```bash
./server 5000
```

On another machine, start the worker using the server machine's reachable IP address:

```bash
./worker SERVER_IP 5000 1
```

Replace `SERVER_IP` with the actual server address. The last argument is `K`, the maximum number of jobs the worker runs at once. It is optional and defaults to 1. Use `ip a` to inspect each machine's addresses.

Run the client from the repository root on either machine, replacing `SERVER_IP` with the server's address. On the server machine only, `127.0.0.1` may also be used for the client:

```bash
./client SERVER_IP 5000 submit 'echo hello' 10
./client SERVER_IP 5000 status T6-1
./client SERVER_IP 5000 fetch T6-1
```

Use the actual ID printed by `submit` in later commands. Here `10` is the timeout in seconds. Priority is optional and ranges from 0 to 9; the default is 0:

```bash
./client SERVER_IP 5000 submit 'echo priority' 10 5
```

To cancel a job:

```bash
./client SERVER_IP 5000 cancel T6-1
```

Stop the worker and server with `Ctrl+C` or `SIGTERM`. Restart the server from the same directory to use its existing `jobs.log` and `out/`. If the server is killed, stop the old worker if it is still running, then start the server and worker again.

## Tests

Run the scripts from the repository root in a disposable test environment:

```bash
make clean && make
bash tests/selfcheck.sh
bash tests/extra_checks.sh
bash tests/recovery_checks.sh
bash tests/aging_trace.sh
bash tests/concurrency_checks.sh
```

The scripts use test ports and may inspect processes. Read the scripts before running them and use an isolated VM. `tests/selfcheck.sh` checks the 13 project rows; `tests/aging_trace.sh` provides a scheduling trace. Run the tests on the final submitted commit.

## Demo

Show the server and worker on two separate machines or on two virtual machines, as described in the project instructions. Display `ip a` on both machines and start the worker with the server's address. Submit a job, show its status and fetch its output. Then kill the server during a running job, restart it from the same directory, restart the worker and show that the accepted job is recovered.

The final two-Ubuntu-machine test has not yet been confirmed. If using two laptops in different networks through a VPN, confirm that setup with the professor before the fair.

## Security and files

Commands run with the worker user's permissions. Use a private, trusted network and a regular user account; this project does not authenticate clients or provide a production sandbox. Do not expose the server port to the public internet.

`jobs.log` and `out/` are runtime data and must not be committed. Keep `report.pdf` in the repository root and ensure its component owners match this table.
