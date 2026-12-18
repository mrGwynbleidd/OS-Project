// shared helpers for server, worker and client
#ifndef COMMON_H
#define COMMON_H
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <sys/types.h>

// size limits
#define LINE 4096      // max length of one protocol line
#define CMD_MAX 3500   // max length of a job command
#define CHUNK 1536     // size of one output chunk
#define MAX_K 64       // max parallel jobs per worker

// set to 1 by SIGTERM / SIGINT
extern volatile sig_atomic_t stopping;

// signals and time
void setup_signals(void);
double mono(void);
int set_cloexec(int fd);

// network io with timeouts (ms)
int connect_to(const char *host, int port);
int read_full_line(int fd, char *buf, size_t cap, int ms);
int write_all(int fd, const void *buf, size_t n, int ms);
int read_exact(int fd, void *buf, size_t n, int ms);
int send_line(int fd, const char *line, int ms);

// input checks
int number(const char *s, unsigned long long max, unsigned long long *out);
int int_arg(const char *s, int min, int max, int *v);
int valid_command(const char *s);

#endif
