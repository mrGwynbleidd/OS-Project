#ifndef SCHEDULER_H
#define SCHEDULER_H
#include "jobs.h"
/* Base priority plus aging: +1 for every 5 s the job has waited. */
long long effective_priority(const Job *j,time_t now);
/* Next QUEUED job to dispatch, or NULL. Call with the jobs mutex held. */
Job *choose_next_locked(Job *head,time_t now,int fifo);
#endif
