/*
 * Luu danh sach vuon va thiet bi ra file text, moi dong 1 ban ghi:
 *   G|<ten vuon>|<vi tri>
 *   D|<ten vuon>|<id>|<loai>|<ip>|<port>|<token hoac ->
 */
#include "garden_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

Garden g_gardens[MAX_GARDENS];
int g_ngardens = 0;
CDevice g_devices[MAX_CDEVICES];
int g_ndevices = 0;

static char store_path[256];
static struct stat loaded_version;
static int version_known, loaded_exists;

int store_load(const char *path){
    version_known = 0;
    if (strlen(path) >= sizeof(store_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    snprintf(store_path, sizeof(store_path), "%s", path);
    g_ngardens = g_ndevices = 0;
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        loaded_exists = 0;
        version_known = errno == ENOENT;
        return -1;
    }
    if (fstat(fileno(f), &loaded_version) != 0) {
        fclose(f);
        return -1;
    }
    loaded_exists = version_known = 1;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *fields[8], *p = line;
        int n = 0;
        while (n < 8 && (fields[n] = strsep(&p, "|")) != NULL) n++;

        if (n >= 3 && strcmp(fields[0], "G") == 0) {
            store_add_garden(fields[1], fields[2]);
        } else if (n >= 7 && strcmp(fields[0], "D") == 0) {
            CDevice *d = store_add_device(fields[1], fields[2], fields[3], fields[4], atoi(fields[5]));
            if (d && strcmp(fields[6], "-") != 0) snprintf(d->token, sizeof(d->token), "%s", fields[6]);
        }
    }
    fclose(f);
    return 0;
}

static int store_write(void){
    char temporary[sizeof(store_path) + 16];
    snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", store_path);
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "w");
    if (f == NULL) {
        int saved = errno;
        close(fd);
        unlink(temporary);
        errno = saved;
        return -1;
    }
    for (int i = 0; i < g_ngardens; i++)
        fprintf(f, "G|%s|%s\n", g_gardens[i].name, g_gardens[i].location);
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        fprintf(f, "D|%s|%s|%s|%s|%d|%s\n", d->garden, d->id, d->type, d->ip, d->port,
                d->token[0] ? d->token : "-");
    }
    int failed = ferror(f);
    if (fflush(f) != 0) failed = 1;
    if (!failed && fsync(fd) != 0) failed = 1;
    if (fclose(f) != 0) failed = 1;
    if (!failed && rename(temporary, store_path) == 0) return 0;
    int saved = errno;
    unlink(temporary);
    errno = saved;
    return -1;
}

int store_save(void){
    if (!version_known) { errno = EIO; return -1; }
    char lock_path[sizeof(store_path) + 8];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", store_path);
    int lock = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (lock < 0) return -1;
    int result = -1;
    if (flock(lock, LOCK_EX | LOCK_NB) == 0) {
        struct stat current;
        int exists = stat(store_path, &current) == 0;
        if (!exists && errno != ENOENT) goto done;
        /* Doi ten nguyen tu van phai ton trong file duoc dat chi doc. */
        if (exists && access(store_path, W_OK) != 0) goto done;
        if (exists != loaded_exists || (exists &&
            (current.st_dev != loaded_version.st_dev ||
             current.st_ino != loaded_version.st_ino ||
             current.st_size != loaded_version.st_size ||
             current.st_mtim.tv_sec != loaded_version.st_mtim.tv_sec ||
             current.st_mtim.tv_nsec != loaded_version.st_mtim.tv_nsec))) {
            errno = ESTALE;
            goto done;
        }
        result = store_write();
        if (result == 0) {
            version_known = stat(store_path, &loaded_version) == 0;
            loaded_exists = 1;
        }
    }
done:;
    int saved = errno;
    close(lock);
    errno = saved;
    return result;
}

Garden *store_find_garden(const char *name){
    for (int i = 0; i < g_ngardens; i++)
        if (strcmp(g_gardens[i].name, name) == 0) return &g_gardens[i];
    return NULL;
}

CDevice *store_find_device(const char *id){
    for (int i = 0; i < g_ndevices; i++)
        if (strcmp(g_devices[i].id, id) == 0) return &g_devices[i];
    return NULL;
}

Garden *store_add_garden(const char *name, const char *location){
    if (store_find_garden(name) || g_ngardens >= MAX_GARDENS) return NULL;
    Garden *g = &g_gardens[g_ngardens++];
    snprintf(g->name, sizeof(g->name), "%s", name);
    snprintf(g->location, sizeof(g->location), "%s", location);
    return g;
}

int store_update_garden(const char *old_name, const char *name, const char *location){
    Garden *g = store_find_garden(old_name);
    if (g == NULL || name[0] == '\0' || strlen(name) >= sizeof(g->name) ||
        strlen(location) >= sizeof(g->location) || strpbrk(name, "|\r\n") ||
        strpbrk(location, "|\r\n")) return -1;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
        if (isspace(*p)) return -1;
    Garden *other = store_find_garden(name);
    if (other != NULL && other != g) return -1;

    /* Sao chep truoc de ho tro ca khi tham so tro vao du lieu dang sua. */
    char previous[sizeof(g->name)], updated[sizeof(g->name)], loc[sizeof(g->location)];
    snprintf(previous, sizeof(previous), "%s", g->name);
    snprintf(updated, sizeof(updated), "%s", name);
    snprintf(loc, sizeof(loc), "%s", location);
    for (int i = 0; i < g_ndevices; i++)
        if (strcmp(g_devices[i].garden, previous) == 0)
            snprintf(g_devices[i].garden, sizeof(g_devices[i].garden), "%s", updated);
    snprintf(g->name, sizeof(g->name), "%s", updated);
    snprintf(g->location, sizeof(g->location), "%s", loc);
    return 0;
}

void store_remove_garden(const char *name){
    for (int i = g_ndevices - 1; i >= 0; i--)
        if (strcmp(g_devices[i].garden, name) == 0) store_remove_device(&g_devices[i]);
    for (int i = 0; i < g_ngardens; i++) {
        if (strcmp(g_gardens[i].name, name) == 0) {
            g_gardens[i] = g_gardens[--g_ngardens];
            return;
        }
    }
}

/* Them moi, hoac cap nhat dia chi neu thiet bi da co trong danh sach */
CDevice *store_add_device(const char *garden, const char *id, const char *type, const char *ip, int port){
    CDevice *d = store_find_device(id);
    if (d == NULL) {
        if (g_ndevices >= MAX_CDEVICES) return NULL;
        d = &g_devices[g_ndevices++];
        memset(d, 0, sizeof(*d));
        snprintf(d->id, sizeof(d->id), "%s", id);
    }
    if (garden != d->garden) snprintf(d->garden, sizeof(d->garden), "%s", garden);
    if (type != d->type) snprintf(d->type, sizeof(d->type), "%s", type);
    if (ip != d->ip) snprintf(d->ip, sizeof(d->ip), "%s", ip);
    d->port = port;
    return d;
}

void store_remove_device(CDevice *d){
    int idx = (int)(d - g_devices);
    memmove(&g_devices[idx], &g_devices[idx + 1], (g_ndevices - idx - 1) * sizeof(CDevice));
    g_ndevices--;
}

int store_count_devices(const char *garden){
    int n = 0;
    for (int i = 0; i < g_ndevices; i++)
        if (strcmp(g_devices[i].garden, garden) == 0) n++;
    return n;
}
