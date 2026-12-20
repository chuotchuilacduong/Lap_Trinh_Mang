#include "atomic_file.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int atomic_write_file(const char *path, int (*write_data)(FILE *, const void *), const void *data){
    char temporary[strlen(path) + sizeof(".tmp.XXXXXX")];
    snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;

    int error = 0;
    FILE *f = fdopen(fd, "w");
    if (f == NULL) {
        error = errno;
        close(fd);
    } else {
        if (write_data(f, data) < 0 || fflush(f) < 0 || fsync(fd) < 0) error = errno;
        if (fclose(f) < 0 && !error) error = errno;
    }
    if (!error && rename(temporary, path) == 0) return 0;
    if (!error) error = errno;
    unlink(temporary);
    errno = error;
    return -1;
}
