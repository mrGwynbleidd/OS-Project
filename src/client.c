// U2410049 BEHRUZ BAXROMJONOV (client side)

#include "protocol.h"   // protocol helper
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int bad(void){   // error message
    fprintf(stderr, "Client: invalid arguments OR input/output error\n"); 
    
    return 1;
}

int main(int argc,char **argv) {
    // server port, job timeout, priority
    int port;
    int timeout;
    int pri = 0;

    // our request and server reply
    char request[LINE];
    char reply[LINE];
    setup_signals();

    if(argc < 5 || int_arg(argv[2], 1, 65535, &port)) { // checking arguments and port
        return bad();
    }
    const char *verb = argv[3];

    if (!strcmp(verb, "submit")) {   // submit request
        // argument count, command, timeout, priority
        if ((argc != 6 && argc != 7) || !valid_command(argv[4]) || int_arg (argv[5], 1, INT_MAX, &timeout) || (argc == 7 && int_arg(argv[6], 0, 9, &pri))) {
            return bad();
        }
        snprintf(request, sizeof request, "SUBMIT %d %d %s", timeout, pri, argv[4]);
    } 
    else {
        // server commands
        const char *v=NULL;
        if(!strcmp(verb, "status")){
            v = "STATUS";
        }
        if(!strcmp(verb, "cancel")){
            v = "CANCEL";
        }
        if(!strcmp(verb, "fetch")){
            v = "FETCH";
        }
        if(!v || argc != 5 || !*argv[4] || strpbrk(argv[4], " \r\n") || strlen(argv[4]) > 100) {    // checking command
            return bad();
        }
        snprintf(request, sizeof request, "%s %s", v, argv[4]);
    }

    int fd = connect_to(argv[1],port);  // connecting to server
    if(fd < 0){ // checking connection
        fprintf(stderr, "client: cannot connect to %s:%s\n", argv[1], argv[2]);
        return 3;
    }

    int rc = 1; // fail
    if(send_line(fd, request, 3000) || read_full_line(fd, reply, sizeof reply, 30000) != 1) {   // sending request
        // closing socket, fail (I/O)
        close(fd);
        return bad();
    }

    char *p=reply, *kind = token(&p);   // response
    if(kind && !strcmp(kind, "OK") &&p){    // text response
        puts(p);
        rc = 0; // success
    }
    else if(kind && !strcmp(kind, "ERR") &&p){  // error response
        int code;
        if (!int_arg(token(&p), 1, 2, &code) &&p){  
            FILE *stream=(code == 2 || strstr(p, "ALREADY FINISHED")) ? stdout:stderr;
            fprintf(stream, "%s\n", p); // server error message
            rc = code;  // error code
        }
    }
    else if(kind &&! strcmp(kind, "DATA")){ // data response
        unsigned long long left;
        if(!number(p, ULLONG_MAX, &left)){  // num of bytes
            char buf[8192]; // temp buffer
            rc = 0; // success
            while(left) {
                // reading and writing
                size_t n = left>sizeof buf ? sizeof buf : (size_t)left;
                if(read_exact (fd, buf, n, 5000)|| write_all(STDOUT_FILENO, buf, n, 5000)) {
                    rc = 1; // fail
                    break;
                }
                left-=n;    // updating num of bytes
            }
        }
    }
    close(fd);  // closing connection
    
    return rc;  // final success or error
}
