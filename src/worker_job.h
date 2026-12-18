#ifndef WORKER_JOB_H
#define WORKER_JOB_H
#include "protocol.h"
// job lifecycle phases. kinda a state machine but simpler
typedef enum { EMPTY, LIVE, DRAINING, READY } Phase;

// why we killed the job - needed so the report isn't just "died"
typedef enum { NONE, TIMEOUT, CANCEL, SHUTDOWN } KillReason;

// one slot per concurrent job. the worker has K of these
typedef struct {
    unsigned long long id;
    pid_t pid,pgid;
    int fd;
    double deadline;
    Phase phase;
    KillReason reason;
    Result result;
    unsigned long long size,sent;
    int begun;
} Slot;

// starts a job: fork, exec, set up the pipe. returns 0 on success
int run_job(Slot *s,unsigned long long id,int timeout,const char *command);

// kill a job's process group and remember the reason
void kill_job(Slot *s,KillReason reason);

// wait for finished children and update their slots
void reap_jobs(Slot *slots,int k);

// reset a slot back to EMPTY after a job is fully done
void slot_clear(Slot *s);

#endif
