#include "storage.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void output_path(char* p, size_t n, unsigned long long id) {
    snprintf(p, n, "out/T6-%llu.out", id);
}
// Prepare the output directory and remove temporary files left by previous runs.
int storage_init(void) {
    if (mkdir("out", 0755) < 0 && errno != EEXIST) return -1;
    DIR* dir = opendir("out");
    if (!dir) return -1;
    struct dirent* e;
    while ((e = readdir(dir))) {
        unsigned long long id, w; int end = 0;
        if (sscanf(e->d_name, "T6-%llu.tmp.%llu%n", &id, &w, &end) == 2 &&
            end == (int)strlen(e->d_name)) {
            if (unlinkat(dirfd(dir), e->d_name, 0) < 0) { closedir(dir); return -1; }
        }
    }
    closedir(dir);
    // Sync the current directory so the directory setup is persisted.
    int fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    int r = fsync(fd); close(fd); return r;
}
// Create a unique temporary file for a worker to write its job report.
int output_temp(unsigned long long id, unsigned long long worker, char* path, size_t n) {
    snprintf(path, n, "out/T6-%llu.tmp.%llu", id, worker);
    return open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
}
// Safely finalize a report: sync it, close it, then rename it to the final filename.
int output_finish(int fd, const char* temp, unsigned long long id) {
    char final[100]; output_path(final, sizeof final, id);
    int r = fsync(fd);
    if (close(fd) < 0) r = -1;
    if (r < 0 || rename(temp, final) < 0) return -1;
    // Sync the output directory so the rename is persisted.
    int d = open("out", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (d < 0) return -1;
    r = fsync(d); close(d); return r;
}
// Open the completed report for reading by its job ID.
int output_open(unsigned long long id) {
    char p[100]; output_path(p, sizeof p, id);
    return open(p, O_RDONLY | O_CLOEXEC);
}
