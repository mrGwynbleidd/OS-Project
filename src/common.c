// common helpers: signals, time, sockets, parsing
#include "common.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

// flag for graceful shutdown
volatile sig_atomic_t stopping;
static void stop_handler(int sig) { (void)sig; stopping = 1; }
// TERM and INT only set the flag, broken pipe is ignored
void setup_signals(void) {
    struct sigaction sa = {0};
    sa.sa_handler = stop_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}
// monotonic time in seconds, not affected by clock changes
double mono(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
// do not pass this fd to child processes
int set_cloexec(int fd) { return fcntl(fd, F_SETFD, FD_CLOEXEC); }
// wait until fd is ready or the deadline passes
static int ready(int fd, short events, double end) {
    struct pollfd p = {fd, events, 0};
    for (;;) {
        double remaining = end - mono();
        if (remaining <= 0) { errno = ETIMEDOUT; return -1; }
        int r = poll(&p, 1, (int)(remaining * 1000) + 1);
        if (r > 0) return 0;
        if (r == 0) { errno = ETIMEDOUT; return -1; }
        if (errno != EINTR) return -1;
    }
}
// non-blocking tcp connect with 3 second limit
int connect_to(const char *host, int port) {
    char service[16];
    struct addrinfo hints = {0}, *list, *p;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(service, sizeof service, "%d", port);
    if (getaddrinfo(host, service, &hints, &list)) return -1;
    int fd = -1;
    for (p = list; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, p->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        if (errno == EINPROGRESS && ready(fd, POLLOUT, mono() + 3) == 0) {
            int err; socklen_t len = sizeof err;
            if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) && err == 0) break;
        }
        close(fd); fd = -1;
    }
    freeaddrinfo(list);
    return fd;
}
// read one line ending with \n; a line without \n is an error
int read_full_line(int fd, char *buf, size_t cap, int ms) {
    double end = mono() + ms / 1000.0;
    size_t n = 0;
    for (;;) {
        char c;
        if (ready(fd, POLLIN, end)) return -1;
        ssize_t r = recv(fd, &c, 1, MSG_DONTWAIT);
        if (r == 0) return n == 0 ? 0 : -1;
        if (r < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return -1;
        }
        if (c == '\n') { buf[n] = 0; return 1; }
        if (c == 0 || c == '\r' || n + 1 >= cap) return -1;
        buf[n++] = c;
    }
}
// write all bytes before the timeout
int write_all(int fd, const void *buf, size_t n, int ms) {
    const char *p = buf;
    double end = mono() + ms / 1000.0;
    while (n) {
        if (ready(fd, POLLOUT, end)) return -1;
        ssize_t r = write(fd, p, n);
        if (r < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (r <= 0) return -1;
        p += r; n -= (size_t)r;
    }
    return 0;
}
// read exactly n bytes before the timeout
int read_exact(int fd, void *buf, size_t n, int ms) {
    char *p = buf;
    double end = mono() + ms / 1000.0;
    while (n) {
        if (ready(fd, POLLIN, end)) return -1;
        ssize_t r = read(fd, p, n);
        if (r < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (r <= 0) return -1;
        p += r; n -= (size_t)r;
    }
    return 0;
}
// send one line and add \n at the end
int send_line(int fd, const char *line, int ms) {
    char b[LINE+1];
    size_t n = strlen(line);
    if (n >= LINE || strchr(line, '\n')) return -1;
    memcpy(b, line, n); b[n++] = '\n';
    return write_all(fd, b, n, ms);
}
// parse a decimal number, digits only, not bigger than max
int number(const char *s, unsigned long long max, unsigned long long *out) {
    if (!s || !*s) return -1;
    for (const char *p=s; *p; p++) if (*p<'0'||*p>'9') return -1;
    errno=0; char *end;
    unsigned long long v=strtoull(s,&end,10);
    if (errno || *end || v>max) return -1;
    *out=v; return 0;
}
// parse an int in range [min, max]
int int_arg(const char *s, int min, int max, int *v) {
    unsigned long long n;
    if (number(s,max,&n) || n<(unsigned)min) return -1;
    *v=(int)n; return 0;
}
// command must be non-empty, short and on one line
int valid_command(const char *s) {
    return s && *s && strlen(s)<=CMD_MAX && !strchr(s,'\n') && !strchr(s,'\r');
}
