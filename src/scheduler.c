#include "scheduler.h"
/* Aging keeps low-priority jobs from waiting forever. */
long long effective_priority(const Job *j,time_t now) {
    /* A clock that jumps back must not give a negative age. */
    long long age=now>j->submitted?(long long)now-(long long)j->submitted:0;
    return j->priority+age/5;
}
/* Highest score wins, ties go to the smaller (older) id.
 * In FIFO mode every score is 0, so it is simply the oldest job. */
Job *choose_next_locked(Job *head,time_t now,int fifo) {
    Job *best=NULL;
    for(Job *j=head;j;j=j->next) {
        if(j->result.state!=QUEUED) continue;
        long long score=fifo?0:effective_priority(j,now);
        long long previous=best&&!fifo?effective_priority(best,now):0;
        if(!best||score>previous||(score==previous&&j->id<best->id)) best=j;
    }
    return best;
}
