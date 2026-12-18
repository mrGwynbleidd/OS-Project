// U2410049 BEHRUZ BAXROMJONOV (client side)
#include "protocol.h"
#include <stdio.h>
#include <string.h>

char *token(char **p) {
    if (!*p || !**p) {  // no text left
        return NULL;
    }
    char *s = *p, *e = strchr(s, ' ');  // finding token and next space
    if (e) {    // space found, token goes
        *e = 0; // replacing space
        *p = e + 1; // moving p after space
    } 
    else {  // no tokens
        *p = NULL;
    }
    return s;
}

int parse_id(const char *s, unsigned long long *id){    // checking job ID format
    return !s || strncmp(s, "T6-", 3) || s[3] == '0' || number(s+3, ULLONG_MAX-1, id) || !*id ? -1 : 0; // missing string, wrong prefix, zero first, invalid num, 0 ID
}
int terminal(State s) { // enum place final state
    return s >= DONE;   // 1 for final state, 0 for queued, running
}
int parse_result(char **p, Result *r) { // parsing text form of job result
    char *s = token(p);
    r->detail=0;    // no extra val
    if (!s) {   // empty
        return -1;
    }
    if(!strcmp(s, "QUEUED")) { // queue
        r->state = QUEUED;
    }
    else if(!strcmp(s, "RUNNING")) { // executing
        r->state = RUNNING; 
    }
    else if(!strcmp(s, "DONE")) {  // finished
        r->state=DONE; 
        return int_arg(token(p), 0, 255, &r->detail);   // exit code
    } 
    else if(!strcmp(s, "CANCELLED")){   // cancelled
        r->state = CANCELLED;
    }
    else if (!strcmp(s, "KILLED")) {    // stopped
        s = token(p);   // reason for stop
        if(!s){ // empty
            return -1;
        }
        if(!strcmp(s, "TIMEOUT")){  // time limit
            r->state = KILLED_TIMEOUT;
        }
        else if(!strcmp(s, "SIGNAL")){  // signal
            r->state=KILLED_SIGNAL; 
            return int_arg(token(p), 1, 127, &r->detail);
        } 
        else{   // unknown kill
            return -1;
        }
    }
    else {  // unknown state
        return -1;
    }

    return 0;
}

void format_result(Result r, char *b, size_t n){    // converting to text format
    switch(r.state) {
      case QUEUED: 
          snprintf(b, n, "QUEUED"); // waiting
          break;
      case RUNNING: 
          snprintf(b, n, "RUNNING");  // running
          break;
      case DONE: 
          snprintf(b, n, "DONE %d", r.detail); // finished + exit code
          break;
      case KILLED_TIMEOUT: 
          snprintf(b, n, "KILLED TIMEOUT"); // timeout
          break;
      case KILLED_SIGNAL: 
          snprintf(b, n, "KILLED SIGNAL %d", r.detail); // signal + number
          break;
      case CANCELLED: 
          snprintf(b, n, "CANCELLED"); // cancelled
          break;
    }
}

static int hexval(char c) { // converting HEX char to 0-15
    if(c >= '0' && c <= '9'){ // decimal
        return c - '0';
    }
    if(c >= 'a' && c <= 'f'){ // lowercase
        return c - 'a' + 10;
    }
    if(c >= 'A' && c <= 'F'){ // uppercase
        return c - 'A' + 10;
    }

    return -1;  // not HEX
}

int decode_hex(const char *s,unsigned char *out,size_t *n) {    // decode HEX to bytes
    size_t len = s?strlen(s) : 0;   // text lenght, 0 if NULL
    if (!len || len % 2 || len > 2 * CHUNK){    // two chars per byte
        return -1;
    }
    *n = len/2; // HEX pair now one byte

    for(size_t i = 0; i <* n; i++) {
        int a = hexval(s[2 * i]), b=hexval(s[2 * i + 1]);   // converting HEX chars in pair
        if (a < 0 || b < 0) {   // invalid
            return -1;
        }
        out[i] = (unsigned char)(a * 16 + b);   // merging a pair to one byte
    }
    return 0;
}

void encode_hex(const unsigned char *data, size_t n, char *out){    // encoding bytes as HEX lowercase
    const char *h= "0123456789abcdef";  // four bit val to HEX char

    for(size_t i=0;i<n;i++){    // converting input byte to two chars
        out[2 * i] = h[data[i] >> 4];   // upper four bits
        out[2 * i + 1] = h[data[i] &15];    // lower four bits
    }
    out[2 * n] = 0; // string char
}
