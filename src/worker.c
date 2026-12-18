#include "worker_job.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>
/* Send one request and read one reply line, 0.5 s for the whole exchange. */
static int rpc(int fd,const char *req,char *reply) {
    double end=mono()+0.5;
    if(send_line(fd,req,250)) return -1;
    int remaining=(int)((end-mono())*1000);
    if(remaining<=0||read_full_line(fd,reply,LINE,remaining)!=1) return -1;
    return 0;
}
static int ack(int fd,const char *req) {
    char b[LINE];return rpc(fd,req,b)||strcmp(b,"OK")?-1:0;
}
/* One report step per call: BEGIN, one hex DATA chunk, or END.
 * Small steps let the main loop keep polling during a long upload. */
static int transfer(int fd,Slot *s) {
    char line[LINE];
    if(s->size==~0ULL) return -1; /* output file unreadable, see reap_jobs */
    if(!s->begun) {
        char state[64];format_result(s->result,state,sizeof state);
        snprintf(line,sizeof line,"REPORT_BEGIN T6-%llu %s %llu",s->id,state,s->size);
        if(ack(fd,line)) return -1;
        s->begun=1;
    } else if(s->sent<s->size) {
        unsigned char data[CHUNK];char hex[CHUNK*2+1];
        size_t n=s->size-s->sent>CHUNK?CHUNK:(size_t)(s->size-s->sent);
        if(read_exact(s->fd,data,n,500)) return -1;
        encode_hex(data,n,hex);
        snprintf(line,sizeof line,"REPORT_DATA T6-%llu %s",s->id,hex);
        if(ack(fd,line)) return -1;
        s->sent+=n;
    } else {
        snprintf(line,sizeof line,"REPORT_END T6-%llu",s->id);
        if(ack(fd,line)) return -1;
        slot_clear(s);
    }
    return 0;
}
/* 1: got RUN or CANCEL, 0: server is IDLE, -1: bad reply or network error. */
static int poll_server(int fd,Slot *slots,int k) {
    char b[LINE],*p=b;
    if(rpc(fd,"POLL",b)) return -1;
    char *verb=token(&p);
    if(!verb) return -1;
    if(!strcmp(verb,"IDLE")&&!p) return 0;
    unsigned long long id;
    if(parse_id(token(&p),&id)) return -1;
    if(!strcmp(verb,"CANCEL")&&!p) {
        reap_jobs(slots,k);
        for(int i=0;i<k;i++) if(slots[i].phase!=EMPTY&&slots[i].id==id) kill_job(&slots[i],CANCEL);
        return 1;
    }
    int timeout,pri;
    if(strcmp(verb,"RUN")||int_arg(token(&p),1,INT_MAX,&timeout)||
       int_arg(token(&p),0,9,&pri)||!valid_command(p)) return -1;
    if(stopping) return -1; /* Don't start it; the server requeues it once we drop. */
    for(int i=0;i<k;i++) if(slots[i].phase==EMPTY) return run_job(&slots[i],id,timeout,p)?-1:1;
    return -1; /* no free slot: server sent more than K jobs */
}
static void pause_tick(void) {
    struct timespec t={0,10000000};nanosleep(&t,NULL);
}
int main(int argc,char **argv) {
    int port,k=1;
    if((argc!=3&&argc!=4)||int_arg(argv[2],1,65535,&port)||
       (argc==4&&int_arg(argv[3],1,MAX_K,&k))) {
        fprintf(stderr,"usage: worker host port [K]\n");return 1;
    }
    setup_signals();setvbuf(stdout,NULL,_IOLBF,0);
    /* Orphaned grandchildren of a job come back to us, not to init. */
    if(prctl(PR_SET_CHILD_SUBREAPER,1)<0){perror("subreaper");return 1;}
    Slot *slots=calloc(k,sizeof *slots);
    if(!slots) return 1;
    for(int i=0;i<k;i++) slots[i].fd=-1;
    int fd=connect_to(argv[1],port);
    char req[LINE],rep[LINE];
    snprintf(req,sizeof req,"HELLO %d",k);
    if(fd<0||rpc(fd,req,rep)||strncmp(rep,"OK WORKER ",10)){
        fprintf(stderr,"worker: cannot connect/register\n");if(fd>=0)close(fd);free(slots);return 1;
    }
    printf("worker: connected to %s:%d, K=%d\n",argv[1],port,k);
    int connected=1,reporting=-1;
    double next_poll=0,stop_by=0;
    while(1) {
        reap_jobs(slots,k);
        double now=mono();
        if(stopping||!connected) {
            /* Shutting down: kill every job, 0.8 s to reap and report. */
            if(!stop_by) stop_by=now+0.8;
            for(int i=0;i<k;i++) kill_job(&slots[i],SHUTDOWN);
        } else {
            for(int i=0;i<k;i++)
                if(slots[i].phase==LIVE&&now>=slots[i].deadline) kill_job(&slots[i],TIMEOUT);
        }
        int left=0,live=0;
        for(int i=0;i<k;i++) {
            if(slots[i].phase!=EMPTY) left++;
            if(slots[i].phase==LIVE||slots[i].phase==DRAINING) live++;
            if(reporting<0&&slots[i].phase==READY) reporting=i;
        }
        if(stop_by&&!live&&(!left||!connected||now>=stop_by)) break;
        if(stop_by&&now>=stop_by) connected=0; /* Out of time: drop the server, keep reaping. */
        /* Only one slot reports at a time. */
        if(connected&&reporting>=0) {
            if(transfer(fd,&slots[reporting])) connected=0;
            if(slots[reporting].phase==EMPTY) reporting=-1;
        }
        /* Every 50 ms: poll up to K times while the server has something for us. */
        if(connected&&!stopping&&mono()>=next_poll) {
            for(int i=0;i<k&&!stopping;i++) {
                int r=poll_server(fd,slots,k);
                if(r<0){connected=0;break;}
                if(!r)break;
            }
            next_poll=mono()+0.05;
        }
        if(reporting<0||!connected) pause_tick();
    }
    if(connected&&mono()+0.5<stop_by) ack(fd,"BYE"); /* only if the reply still fits */
    close(fd);
    for(int i=0;i<k;i++) slot_clear(&slots[i]);
    free(slots);
    printf("worker: stopped\n");
    return 0;
}
