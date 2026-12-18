//import libs
#ifndef JOBS_H
#define JOBS_H
#include "protocol.h"
#include <pthread.h>

// job data
typedef struct Job {
    unsigned long long id, worker;
    int timeout, priority, cancel_pending, cancel_sent;
    time_t submitted;
    Result result;
    char *command;
    struct Job *next;
} Job;

// shared job list and next id
extern Job *jobs;
extern unsigned long long next_id;

// lock and signal for job changes
extern pthread_mutex_t mutex;
extern pthread_cond_t changed;
Job *find_job(unsigned long long id);
int jobs_open(void);
void jobs_close(void);
Job *submit_locked(int timeout,int priority,const char *command);
void state_locked(Job *j,Result result,unsigned long long worker);

#endif
