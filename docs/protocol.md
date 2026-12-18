# Protocol v1
Each control line ends in LF. No CR/NUL, headers <4096 bytes. Commands are a remainder of the line, not tokenized by the server or worker; max 3500 bytes. Decimal fields use strict digit/range validation. One client connection carries one request and one response. Worker connects into the same port and retains one synchronous connection. The table is shared by all server handlers under one mutex. Each connection is owned by exactly one handler; no concurrent socket writes.
 
Client:
- SUBMIT timeout priority command -> OK T6-n
- STATUS id -> OK id state [detail]
- CANCEL id -> OK id CANCELLED or ERR 1 id ALREADY FINISHED
- FETCH id -> DATA n + exactly n raw bytes (no terminator) or ERR 1 id NOT FINISHED
- unknown ID -> ERR 2 id UNKNOWN; malformed -> ERR 1 BAD REQUEST; storage failure -> ERR 1 STORAGE ERROR or connection closed on fatal journal failure.
 
Worker:
- HELLO K -> OK WORKER wid
- POLL -> RUN id timeout priority command | CANCEL id | IDLE
- REPORT_BEGIN id DONE code size | REPORT_BEGIN id KILLED TIMEOUT size | REPORT_BEGIN id KILLED SIGNAL sig size | REPORT_BEGIN id CANCELLED size -> OK
- REPORT_DATA id hex -> OK (1–1536 decoded bytes)
- REPORT_END id -> OK (exact claimed length, output fsync/rename, then journal commit)
- BYE -> OK. Invalid/stale reports -> ERR 1 BAD REPORT and disconnect.
 
The worker polls for cancel even when full. While reporting a large result, the worker sends one hex chunk per iteration, reaps and checks other slots between chunks. It has a single output transfer in progress per session. The server alone decides which jobs to assign. Connection failure causes worker cleanup and server requeue of assigned, unconfirmed work. Worker I/O uses a 500ms total budget per RPC; shutdown stops reporting when the remaining budget is exhausted. SIGPIPE is ignored by all three programs; the child restores default signals before exec. The server uses nonblocking accept4 and bounded line reads to avoid professor net.h's truncated line and process-exiting connect/accept helpers. net.h and journal.h originals remain unchanged.
