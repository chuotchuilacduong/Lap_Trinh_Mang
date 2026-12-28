/* Giao tiep voi thiet bi: ket noi TCP, gui lenh, quet UDP va App ID. */
#include "device_client.h"
#include "atomic_file.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define CONNECT_TIMEOUT_MS 3000
#define REPLY_TIMEOUT_MS 5000

/* ===================== Ket noi TCP toi thiet bi ===================== */

int link_connect(Link *l, const char *ip, int port){
    sb_init(&l->sb);
    l->fd = tcp_connect(ip, port, CONNECT_TIMEOUT_MS);
    return l->fd < 0 ? -1 : 0;
}

void link_close(Link *l){
    send_linef(l->fd, "QUIT");
    close(l->fd);
}

int link_request(Link *l, char *msg, size_t sz, const char *cmd){
    char line[MAX_LINE];
    if (send_linef(l->fd, "%s", cmd) < 0 || link_read_line(l, line, sizeof(line)) != 1) {
        snprintf(msg, sz, "Mat ket noi hoac thiet bi khong phan hoi");
        return -1;
    }
    char *sp = strchr(line, ' ');
    snprintf(msg, sz, "%s", sp ? sp + 1 : "");
    return atoi(line);
}

int link_read_line(Link *l, char *line, size_t sz){
    return recv_line(l->fd, &l->sb, line, sz, REPLY_TIMEOUT_MS);
}

/* ===================== Phan tich INFO ===================== */

int parse_kv(char *s, KV *kv, int max){
    int n = 0;
    char *save;
    for (char *tok = strtok_r(s, " ", &save); tok && n < max; tok = strtok_r(NULL, " ", &save)) {
        char *eq = strchr(tok, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        snprintf(kv[n].key, sizeof(kv[n].key), "%s", tok);
        snprintf(kv[n].val, sizeof(kv[n].val), "%s", eq + 1);
        n++;
    }
    return n;
}

const char *kv_get(const KV *kv, int n, const char *key){
    for (int i = 0; i < n; i++)
        if (strcmp(kv[i].key, key) == 0) return kv[i].val;
    return "?";
}

/* ===================== Quet thiet bi ===================== */

int scan_open(const char *bcast, int port, const char *app_id){
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port);
    if (inet_pton(AF_INET, bcast, &dst.sin_addr) != 1) {
        errno = EINVAL;
        return -1;
    }
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return -1;
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));

    char msg[MAX_LINE];
    int len = snprintf(msg, sizeof(msg), "SCAN %s\r\n", app_id);
    if (sendto(s, msg, len, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) {
        int saved = errno;
        close(s);
        errno = saved;
        return -1;
    }
    return s;
}

int scan_collect(int s, Found *found, int max, int timeout_ms){
    char msg[MAX_LINE];
    int nf = 0;
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (1) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        int left = timeout_ms - (int)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
        if (left <= 0) break;
        struct pollfd pfd = { .fd = s, .events = POLLIN };
        if (poll(&pfd, 1, left) <= 0) break;

        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(s, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&from, &flen);
        if (n <= 0) continue;
        msg[n] = '\0';

        Found f;
        f.garden[0] = '\0';
        if (sscanf(msg, "DEVICE %31s %15s %d %7s %31s", f.id, f.type, &f.port, f.power, f.garden) < 4) continue;
        if (strcmp(f.garden, "-") == 0 || strchr(f.garden, '|')) f.garden[0] = '\0';
        inet_ntop(AF_INET, &from.sin_addr, f.ip, sizeof(f.ip));
        int dup = 0;
        for (int i = 0; i < nf; i++)
            if (strcmp(found[i].id, f.id) == 0 && strcmp(found[i].ip, f.ip) == 0 && found[i].port == f.port) dup = 1;
        if (!dup && nf < max) found[nf++] = f;
    }
    close(s);
    return nf;
}

int scan_same_device(const Found *found, int n, int i, const char *garden){
    for (int k = 0; k < n; k++)
        if (k != i && strcmp(found[k].id, found[i].id) == 0) return 0;
    return found[i].garden[0] == '\0' || strcmp(found[i].garden, garden) == 0;
}

/* ===================== App ID ===================== */

static int write_app_id(FILE *f, const void *app){
    return fprintf(f, "%s\n", (const char *)app) < 0 ? -1 : 0;
}

int app_id_load(const char *dir, char *id, size_t sz){
    char path[256], lock_path[256], buf[32];
    snprintf(path, sizeof(path), "%s/app_id", dir);
    snprintf(lock_path, sizeof(lock_path), "%s/app_id.lock", dir);
    int lock = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (lock < 0) return -1;
    int result = -1;
    if (flock(lock, LOCK_EX) < 0) goto done;
    FILE *f = fopen(path, "r");
    if (f) {
        int read_id = fscanf(f, "%31s", buf);
        int read_error = ferror(f);
        if (fclose(f) < 0 || read_error) goto done;
        if (read_id == 1) {
            snprintf(id, sz, "%s", buf);
            result = 0;
            goto done;
        }
    } else if (errno != ENOENT) {
        goto done;
    }

    // Lan dau cai dat: sinh App ID ngau nhien
    unsigned char raw[4];
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0 || read(fd, raw, sizeof(raw)) != (ssize_t)sizeof(raw))
        for (size_t i = 0; i < sizeof(raw); i++) raw[i] = rand() & 0xFF;
    if (fd >= 0) close(fd);
    snprintf(id, sz, "APP-%02X%02X%02X%02X", raw[0], raw[1], raw[2], raw[3]);

    result = atomic_write_file(path, write_app_id, id);
done:;
    int saved = errno;
    close(lock);
    errno = saved;
    return result;
}
