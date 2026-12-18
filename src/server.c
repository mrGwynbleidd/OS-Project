//import libs
#define _GNU_SOURCE
#include "jobs.h"
#include "scheduler.h"
#include "storage.h"
#include "net.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

// client or worker connection
typedef struct Connection {
    int fd;
    struct Connection *next;
} Connection;

// worker data
typedef struct {
    unsigned long long wid;
    int capacity,busy;
    int report_fd;
    unsigned long long report_id,size,received;
    Result result;
    char temp[100];
} Session;
static Connection *connections;
static unsigned long long next_worker=1;
static int active,closing,fifo;
static int reply(int fd,const char *s){return send_line(fd,s,3000);}
static int valid_assignment(Job *j,Session *s) {
    return j&&j->result.state==RUNNING&&j->worker==s->wid;
}

// handle client request
static void client_request(int fd,char *line) {
    char *p=line,*verb=token(&p),b[LINE];
    if(!verb) {reply(fd,"ERR 1 BAD REQUEST");return;}

    // check and add new job
    if(!strcmp(verb,"SUBMIT")) {
        int t,pri;
        if(int_arg(token(&p),1,INT_MAX,&t)||int_arg(token(&p),0,9,&pri)||!valid_command(p)) {
            reply(fd,"ERR 1 BAD REQUEST");return;
        }
        pthread_mutex_lock(&mutex);
        Job *j=closing?NULL:submit_locked(t,pri,p);
        if(j){snprintf(b,sizeof b,"OK T6-%llu",j->id);printf("server: accepted T6-%llu\n",j->id);}
        else strcpy(b,"ERR 1 STORAGE ERROR");
        pthread_mutex_unlock(&mutex);
        reply(fd,b);return;
    }

    char *idstr=token(&p);
    if(!idstr||!*idstr||p||strlen(idstr)>100||
       (strcmp(verb,"STATUS")&&strcmp(verb,"FETCH")&&strcmp(verb,"CANCEL"))) {
        reply(fd,"ERR 1 BAD REQUEST");return;
    }

    unsigned long long id=0;
    pthread_mutex_lock(&mutex);
    Job *j=parse_id(idstr,&id)?NULL:find_job(id);
    int out=-1;
    if(!j) snprintf(b,sizeof b,"ERR 2 %s UNKNOWN",idstr);
    else if(!strcmp(verb,"STATUS")) {
        // send current job state
        char state[64];format_result(j->result,state,sizeof state);
        snprintf(b,sizeof b,"OK %s %s",idstr,state);
    } else if(!strcmp(verb,"FETCH")) {
        // open output only if job is finished
        if(!terminal(j->result.state)) snprintf(b,sizeof b,"ERR 1 %s NOT FINISHED",idstr);
        else if((out=output_open(j->id))<0) strcpy(b,"ERR 1 STORAGE ERROR");
    } else {
        int requested=0;
        // cancel job or wait for worker
        while(!closing&&!terminal(j->result.state)) {
            // cancel queued job directly
            if(j->result.state==QUEUED) {
                char temp[100];
                int f=output_temp(j->id,0,temp,sizeof temp);
                if(f<0||output_finish(f,temp,j->id)) break;
                state_locked(j,(Result){CANCELLED,0},0);
                requested=1;break;
            }
            // ask worker to cancel running job
            requested=1;j->cancel_pending=1;
            pthread_cond_wait(&changed,&mutex);
        }
        
        if(requested&&j->result.state==CANCELLED) snprintf(b,sizeof b,"OK %s CANCELLED",idstr);
        else if(terminal(j->result.state)) snprintf(b,sizeof b,"ERR 1 %s ALREADY FINISHED",idstr);
        else strcpy(b,"ERR 1 STORAGE ERROR");
    }

    pthread_mutex_unlock(&mutex);
    // send saved output to client
    if(out>=0) {
        struct stat st;
        if(fstat(out,&st)||st.st_size<0) reply(fd,"ERR 1 STORAGE ERROR");
        else {
            snprintf(b,sizeof b,"DATA %llu",(unsigned long long)st.st_size);
            if(reply(fd,b)==0) {
                char data[8192]; ssize_t n;
                while((n=read(out,data,sizeof data))!=0) {
                    if(n<0){if(errno==EINTR)continue;break;}
                    if(write_all(fd,data,n,3000))break;
                }
            }
        }
        close(out);
    } else reply(fd,b);
}

// handle message from worker
static int worker_message(int fd,Session *s,char *line) {
    char b[LINE],*p=line,*verb=token(&p);
    if(!verb) return -1;
    // worker asks what to do next
    if(!strcmp(verb,"POLL")&&!p) {
        strcpy(b,"IDLE");
        pthread_mutex_lock(&mutex);
        if(!closing) {
            Job *cancel=NULL;
            for(Job *j=jobs;j;j=j->next)
                if(valid_assignment(j,s)&&j->cancel_pending&&!j->cancel_sent){cancel=j;break;}
            // send cancel before looking for new job
            if(cancel) {
                cancel->cancel_sent=1;snprintf(b,sizeof b,"CANCEL T6-%llu",cancel->id);
            } else if(s->busy<s->capacity) {
                // send next job if worker has free slots
                time_t now=time(NULL);Job *j=choose_next_locked(jobs,now,fifo);
                if(j) {
                    state_locked(j,(Result){RUNNING,0},s->wid);s->busy++;
                    printf("server: dispatch %lld T6-%llu worker=%llu base=%d effective=%lld\n",(long long)now,j->id,s->wid,j->priority,effective_priority(j,now));
                    snprintf(b,sizeof b,"RUN T6-%llu %d %d %s",j->id,j->timeout,j->priority,j->command);
                }
            }
        }
        pthread_mutex_unlock(&mutex);
        return reply(fd,b);
    }
    if(!strcmp(verb,"BYE")&&!p){reply(fd,"OK");return -1;}
    unsigned long long id;
    if(parse_id(token(&p),&id)) goto bad;
    // check result and open temp file
    if(!strcmp(verb,"REPORT_BEGIN")) {
        Result r;unsigned long long size;
        if(s->report_fd>=0||parse_result(&p,&r)||!terminal(r.state)||
           number(token(&p),LLONG_MAX,&size)||p) goto bad;
        pthread_mutex_lock(&mutex);
        Job *j=find_job(id);
        int valid=valid_assignment(j,s)&& (r.state!=CANCELLED||j->cancel_pending);
        pthread_mutex_unlock(&mutex);
        if(!valid) goto bad;
        s->report_fd=output_temp(id,s->wid,s->temp,sizeof s->temp);
        if(s->report_fd<0) goto bad;
        s->report_id=id;s->size=size;s->received=0;s->result=r;
        return reply(fd,"OK");
    }
    if(s->report_fd<0||id!=s->report_id) goto bad;
    // read and save part of output
    if(!strcmp(verb,"REPORT_DATA")) {
        unsigned char data[CHUNK];size_t n;
        if(decode_hex(p,data,&n)||n>s->size-s->received) goto bad;
        if(write_all(s->report_fd,data,n,3000)) goto bad;
        s->received+=n;return reply(fd,"OK");
    }
    // save full output before changing job state
    if(!strcmp(verb,"REPORT_END")&&!p&&s->received==s->size) {
        int ret=output_finish(s->report_fd,s->temp,id);s->report_fd=-1;
        if(ret) goto bad;
        s->temp[0]=0;
        pthread_mutex_lock(&mutex);
        Job *j=find_job(id);
        if(!valid_assignment(j,s)){pthread_mutex_unlock(&mutex);goto bad;}
        state_locked(j,s->result,0);s->busy--;
        char state[64];format_result(s->result,state,sizeof state);
        printf("server: finished T6-%llu %s\n",id,state);
        pthread_mutex_unlock(&mutex);
        return reply(fd,"OK");
    }
bad:
    reply(fd,"ERR 1 BAD REPORT");return -1;
}

// give worker id and wait for messages
static void worker_session(int fd,int k) {
    Session s={.capacity=k,.report_fd=-1};
    pthread_mutex_lock(&mutex);s.wid=next_worker++;pthread_mutex_unlock(&mutex);
    char line[LINE];snprintf(line,sizeof line,"OK WORKER %llu",s.wid);
    if(reply(fd,line)==0)
        while(read_full_line(fd,line,sizeof line,15000)==1&&worker_message(fd,&s,line)==0){}
    if(s.report_fd>=0) close(s.report_fd);
    if(s.temp[0]) unlink(s.temp);
    pthread_mutex_lock(&mutex);
    // put running jobs back in queue if worker disconnects
    for(Job *j=jobs;j;j=j->next)
        if(valid_assignment(j,&s)) state_locked(j,(Result){QUEUED,0},0);
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
}

// one thread handles one connection
static void *handler(void *arg) {
    Connection *c=arg;int fd=c->fd;
    char line[LINE];
    if(read_full_line(fd,line,sizeof line,15000)==1) {
        // check if connection is from worker or client
        if(!strncmp(line,"HELLO ",6)) {
            int k;
            if(!int_arg(line+6,1,MAX_K,&k)) worker_session(fd,k);
            else reply(fd,"ERR 1 BAD REQUEST");
        } else client_request(fd,line);
    }
    pthread_mutex_lock(&mutex);
    // remove connection from list
    Connection **p=&connections;
    while(*p!=c) p=&(*p)->next;
    *p=c->next;close(fd);free(c);active--;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);return NULL;
}

int main(int argc,char **argv) {
    int port;
    if(argc!=2||int_arg(argv[1],1,65535,&port)){fprintf(stderr,"usage: server port\n");return 1;}
    setup_signals();setvbuf(stdout,NULL,_IOLBF,0);
    const char *policy=getenv("JOB_POLICY");fifo=policy&&!strcmp(policy,"fifo");
    if(jobs_open()){perror("server: recovery");jobs_close();return 1;}
    // open server socket
    int listener=server_listen(port);
    if(fcntl(listener,F_SETFL,O_NONBLOCK)<0){perror("listener");close(listener);jobs_close();return 1;}
    printf("server: listening on port %d\n",port);
    // accept new connections until server stops
    while(!stopping) {
        struct pollfd p={listener,POLLIN,0};
        if(poll(&p,1,100)<=0) continue;
        int fd=accept4(listener,NULL,NULL,SOCK_CLOEXEC|SOCK_NONBLOCK);
        if(fd<0) continue;
        Connection *c=malloc(sizeof *c);
        if(!c){close(fd);continue;}
        c->fd=fd;
        printf("server: client connected fd=%d\n",fd);
        pthread_mutex_lock(&mutex);c->next=connections;connections=c;active++;
        // start thread for connection
        pthread_t thread;
        int rc=pthread_create(&thread,NULL,handler,c);
        if(rc){connections=c->next;active--;close(fd);free(c);}
        else pthread_detach(thread);
        pthread_mutex_unlock(&mutex);
    }
    close(listener);
    printf("server: shutting down\n");
    pthread_mutex_lock(&mutex);closing=1;
    for(Connection *c=connections;c;c=c->next) shutdown(c->fd,SHUT_RDWR);
    pthread_cond_broadcast(&changed);
    struct timespec end;clock_gettime(CLOCK_REALTIME,&end);end.tv_sec++;
    // wait for all connections to close
    while(active) {
        if(pthread_cond_timedwait(&changed,&mutex,&end)==ETIMEDOUT) _exit(1);
    }
    pthread_mutex_unlock(&mutex);
    jobs_close();return 0;
}
