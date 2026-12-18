CC = gcc
CFLAGS = -Wall -Wextra -O2 -g -pthread
COMMON = src/common.c src/protocol.c
HEADERS = $(wildcard src/*.h)
.PHONY: all clean
all: server worker client
server: src/server.c src/jobs.c src/scheduler.c src/storage.c $(COMMON) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)
worker: src/worker.c src/worker_job.c $(COMMON) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)
client: src/client.c $(COMMON) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)
clean:
	rm -f server worker client
