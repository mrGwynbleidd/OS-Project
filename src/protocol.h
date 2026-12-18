// U2410049 BEHRUZ BAXROMJONOV (client side)
#ifndef PROTOCOL_H
#define PROTOCOL_H
#include "common.h"
#include <limits.h>
#include <time.h>

typedef enum {	// states of job
	QUEUED, RUNNING, DONE, KILLED_TIMEOUT, KILLED_SIGNAL, CANCELLED
} State;
typedef struct {	// storing job state
	State state; 
	int detail; 
} Result;

char *token(char **p);	// token
int parse_id(const char *s, unsigned long long *id);	// ID
int parse_result(char **p, Result *r);	// reading & converting

void format_result(Result r, char *buf, size_t n);	// converting
int terminal(State s);	// final state
int decode_hex(const char *s, unsigned char *out, size_t *n);	// converting HEX to bytes

void encode_hex(const unsigned char *data, size_t n, char *out);	// converting bytes to HEX
#endif
