//import libs
#include "jobs.h"
#include "storage.h"
#include "journal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
Job *jobs;

unsigned long long next_id=1;
pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static int journal=-1;

// find job by id
Job *find_job(unsigned long long id) {
    for(Job *j=jobs;j;j=j->next) if(j->id==id) return j;
    return NULL;
}
static void fatal(const char *reason) { fprintf(stderr,"server: %s; stopping without ACK\n",reason); _exit(1); }
// check job change and allocate memory before writing to journal
typedef struct {Job *job; Result result; int new_job;} Change;
static int prepare(const char *line,Change *c) {
    char b[LINE]; snprintf(b,sizeof b,"%s",line);
    char *p=b,*kind=token(&p);
    unsigned long long id;
    memset(c,0,sizeof *c);
    if(!kind||parse_id(token(&p),&id)) return -1;
    Job *j=find_job(id);
    // create new job if line is SUBMIT
    if(!strcmp(kind,"SUBMIT")) {
        int timeout,pri; unsigned long long when;
        if(j||int_arg(token(&p),1,INT_MAX,&timeout)||int_arg(token(&p),0,9,&pri)||
           number(token(&p),LLONG_MAX,&when)||!valid_command(p)) return -1;
        j=calloc(1,sizeof *j);
        if(!j) fatal("out of memory");
        j->command=strdup(p);
        if(!j->command) fatal("out of memory");
        j->id=id;j->timeout=timeout;j->priority=pri;j->submitted=(time_t)when;
        c->new_job=1;c->result=(Result){QUEUED,0};
    } else if(!strcmp(kind,"STATE")) {
        // check if job can move to new state
        if(!j||parse_result(&p,&c->result)||p) return -1;
        State old=j->result.state,s=c->result.state;
        if(!((old==QUEUED&&(s==RUNNING||s==CANCELLED))||
             (old==RUNNING&&(s==QUEUED||terminal(s))))) return -1;
    } else return -1;
    c->job=j;return 0;
}
// change job in memory without writing to journal
static void apply(Change *c,unsigned long long worker) {
    Job *j=c->job;
    if(c->new_job){
        j->next=jobs;jobs=j;
        if(j->id>=next_id) next_id=j->id+1;
    }
    j->result=c->result;
    j->worker=c->result.state==RUNNING?worker:0;
    j->cancel_pending=j->cancel_sent=0;
}
// save change in journal before updating job
static Job *commit_locked(const char *line,unsigned long long worker) {
    Change c;
    if(prepare(line,&c)) fatal("invalid internal state transition");
    if(journal_append(journal,line)) fatal("journal_append failed");
    apply(&c,worker);
    pthread_cond_broadcast(&changed);
    return c.job;
}
// add job with next id
Job *submit_locked(int timeout,int priority,const char *command) {
    char line[LINE];
    if(next_id==ULLONG_MAX) return NULL;
    snprintf(line,sizeof line,"SUBMIT T6-%llu %d %d %lld %s",next_id,timeout,priority,(long long)time(NULL),command);
    return commit_locked(line,0);
}
// save new job state
void state_locked(Job *j,Result result,unsigned long long worker) {
    char s[64],line[LINE];format_result(result,s,sizeof s);
    snprintf(line,sizeof line,"STATE T6-%llu %s",j->id,s);
    commit_locked(line,worker);
}
// load jobs on server start
int jobs_open(void) {
    journal=journal_open("jobs.log");
    if(journal<0||set_cloexec(journal)<0||storage_init()) return -1;
    int r=journal_read_open("jobs.log");
    if(r<0) return -1;
    char line[JOURNAL_LINE];
    // compare file position with file size to check for read errors
    off_t size=lseek(r,0,SEEK_END);
    if(size<0||lseek(r,0,SEEK_SET)<0){close(r);return -1;}
    // read journal line by line
    while(journal_next(r,line,sizeof line)==1) {
        Change c;
        if(prepare(line,&c)==0) apply(&c,0);
        else fprintf(stderr,"server: skipped invalid journal line\n");
    }
    off_t end=lseek(r,0,SEEK_CUR);
    journal_read_close(r);
    if(end!=size) return -1;
    for(Job *j=jobs;j;j=j->next) {
        // put running jobs back in queue
        if(j->result.state==RUNNING) state_locked(j,(Result){QUEUED,0},0);
        else if(terminal(j->result.state)) {
            int fd=output_open(j->id);if(fd<0) return -1;close(fd);
        }
    }
    return 0;
}
// free jobs and close journal
void jobs_close(void) {
    while(jobs){Job *j=jobs;jobs=j->next;free(j->command);free(j);}
    if(journal>=0) close(journal);
}
