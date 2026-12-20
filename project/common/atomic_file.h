#ifndef ATOMIC_FILE_H
#define ATOMIC_FILE_H

#include <stdio.h>

/* Ghi file rieng (0600) roi thay the file dich trong cung thu muc. */
int atomic_write_file(const char *path, int (*write_data)(FILE *, const void *), const void *data);

#endif
