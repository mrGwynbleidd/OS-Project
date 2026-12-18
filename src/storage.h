#ifndef STORAGE_H
#define STORAGE_H
#include "common.h"

// Storage interface: initialize output files and create, finalize, or open reports.
// Initialize the output directory and clean up stale temporary files.
int storage_init(void);
// Create a temporary report file for the specified job and worker.
int output_temp(unsigned long long id, unsigned long long worker, char* path, size_t n);
// Commit a temporary report as the final output file.
int output_finish(int fd, const char* temp, unsigned long long id);
// Open the final report associated with the specified job.
int output_open(unsigned long long id);
#endif
