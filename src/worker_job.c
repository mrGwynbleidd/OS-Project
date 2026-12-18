#include "worker_job.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
void slot_clear(Slot *s) {
    if(s->fd>=0) close(s->fd);
    memset(s,0,sizeof *s);s->fd=-1;
}
int run_job(Slot *s,unsigned long long id,int timeout,const char *command) {
    char path[]="/tmp/soc3010-job.XXXXXX";
    int fd=mkstemp(path);
    if(fd<0) return -1;
    if(unlink(path)||set_cloexec(fd)){close(fd);return -1;}
    s->fd=fd;s->id=id;s->deadline=mono()+timeout;s->phase=LIVE;
    pid_t pid=fork();
    if(pid<0) {
        dprintf(fd,"worker: fork failed: %s\n",strerror(errno));
        s->result=(Result){DONE,125};s->phase=DRAINING;return 0;
    }
    if(pid==0) {
        if(setpgid(0,0)<0) _exit(125);
        if(dup2(fd,STDOUT_FILENO)<0||dup2(fd,STDERR_FILENO)<0) _exit(125);
        int in=open("/dev/null",O_RDONLY);
        if(in<0||dup2(in,STDIN_FILENO)<0) _exit(125);
        if(in>2) close(in);
        if(fd>2) close(fd);
        signal(SIGTERM,SIG_DFL);signal(SIGINT,SIG_DFL);signal(SIGPIPE,SIG_DFL);
        sigset_t mask;sigemptyset(&mask);sigprocmask(SIG_SETMASK,&mask,NULL);
        execl("/bin/sh","sh","-c",command,(char *)NULL);
        perror("exec");_exit(127);
    }
    //Parent and child both set the group to close the fork or exec race.
    if(setpgid(pid,pid)<0&&errno!=EACCES&&errno!=ESRCH) perror("setpgid");
    s->pid=s->pgid=pid;
    printf("worker: run T6-%llu pid=%ld pgid=%ld\n",id,(long)pid,(long)pid);
    return 0;
}
void kill_job(Slot *s,KillReason reason) {
    if(s->phase==LIVE&&s->pgid>0&&s->reason==NONE) {
        if(kill(-s->pgid,SIGKILL)==0) s->reason=reason;
        else if(errno!=ESRCH) perror("kill group");
    }
}
void reap_jobs(Slot *slots,int k) {
    int status;pid_t pid;
    for(;;) {
        pid=waitpid(-1,&status,WNOHANG);
        if(pid<0&&errno==EINTR) continue;
        if(pid<=0) break;
        for(int i=0;i<k;i++) {
            Slot *s=&slots[i];
            if(s->phase!=LIVE||s->pid!=pid) continue;
            if(WIFEXITED(status)) s->result=(Result){DONE,WEXITSTATUS(status)};
            else if(WIFSIGNALED(status)) {
                if(s->reason==TIMEOUT) s->result=(Result){KILLED_TIMEOUT,0};
                else if(s->reason==CANCEL) s->result=(Result){CANCELLED,0};
                else s->result=(Result){KILLED_SIGNAL,WTERMSIG(status)};
            } else continue;
            s->phase=DRAINING;
            // A shell can exit while its background children are still alive
            if(s->pgid>0) kill(-s->pgid,SIGKILL);
            break;
        }
    }
    for(int i=0;i<k;i++) {
        Slot *s=&slots[i];
        if(s->phase!=DRAINING) continue;
        // As subreaper we reap adopted descendants before reporting
        if(s->pgid>0&&(kill(-s->pgid,0)==0||errno!=ESRCH)) continue;
        struct stat st;
        if(fstat(s->fd,&st)<0||lseek(s->fd,0,SEEK_SET)<0) {
            // Leave unusable output unconfirmed and caller disconnects.
            s->size=~0ULL;
        } else s->size=(unsigned long long)st.st_size;
        s->phase=READY;
        char b[64];format_result(s->result,b,sizeof b);
        printf("worker: reaped T6-%llu %s\n",s->id,b);
    }
}
