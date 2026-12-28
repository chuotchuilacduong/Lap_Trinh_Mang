/*
 * Chuong trinh mo phong cac cam bien va thiet bi trong vuon cay.
 *
 * - File cau hinh khai bao vuon bang dong "garden <ten>"; cac thiet bi phia duoi thuoc vuon do
 *   va dung chung 1 manh dat. Moi vuon co manh dat rieng.
 * - Moi thiet bi co ID duy nhat, mat khau va cong TCP rieng.
 * - Tat ca thiet bi cung nghe thong diep quet (UDP) tren cong scan_port.
 * - Vao/ra socket dung poll(): 1 tien trinh, 1 luong phuc vu dong thoi
 *   socket UDP, cac socket lang nghe va moi ket noi cua ung dung dieu khien.
 * - Dong ho mo phong: moi giay thuc troi qua `speed` phut mo phong.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "net.h"
#include "device.h"
#include "sim_session.h"

#define MAX_DEVICES 16
#define MAX_CONNS 1000
#define CHECKPOINT_MS 5000

typedef struct {
    int fd;
    int dev;              // chi so thiet bi ma ket noi nay di vao
    char peer[32];
    StreamBuf sb;
} Conn;

static Device devices[MAX_DEVICES];
static int n_devices = 0;
static Conn conns[MAX_CONNS];
static int scan_port = DEFAULT_SCAN_PORT;
static int speed = 10;
static volatile sig_atomic_t running = 1;

static void on_signal(int sig){
    (void)sig;
    running = 0;
}

/* Chon vuon cho cac thiet bi khai bao tiep theo. Tra ve NULL neu qua nhieu vuon */
static Plot *select_plot(const char *name){
    for (int i = 0; i < g_nplots; i++)
        if (strcmp(g_plots[i].name, name) == 0) return &g_plots[i];
    if (n_devices == 0 && g_plots[0].name[0] == '\0') {   // chua ai dung vuon khong ten
        plot_init(&g_plots[0], name);
        return &g_plots[0];
    }
    if (g_nplots >= MAX_PLOTS) return NULL;
    plot_init(&g_plots[g_nplots], name);
    return &g_plots[g_nplots++];
}

static int load_config(const char *path){
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        perror(path);
        return -1;
    }
    char line[256], type[32], id[32], pass[64], extra[2];
    int port;
    plot_init(&g_plots[0], "");
    g_nplots = 1;
    Plot *plot = &g_plots[0];
    while (fgets(line, sizeof(line), f)) {
        char *p = line + strspn(line, " \t");
        if (*p == '#' || *p == '\n' || *p == '\0') continue;
        if (sscanf(p, "speed %d", &speed) == 1) continue;
        if (sscanf(p, "scan_port %d", &scan_port) == 1) continue;
        if (strncmp(p, "garden", 6) == 0 && strchr(" \t\r\n", p[6])) {
            // extra: ten co dau cach hoac dai qua 31 byte
            int fields = sscanf(p + 6, "%31s %1s", id, extra);
            plot = fields == 1 && strcmp(id, "-") != 0 && !strchr(id, '|') ? select_plot(id) : NULL;
            if (plot == NULL) {
                fprintf(stderr, "Ten vuon khong hop le hoac qua nhieu vuon: %s", p);
                fclose(f);
                return -1;
            }
            continue;
        }
        if (sscanf(p, "%31s %31s %63s %d", type, id, pass, &port) != 4) {
            fprintf(stderr, "Bo qua dong cau hinh: %s", p);
            continue;
        }
        int t = dev_type_parse(type);
        if (t < 0 || n_devices >= MAX_DEVICES) {
            fprintf(stderr, "Loai thiet bi khong hop le hoac qua nhieu thiet bi: %s\n", type);
            continue;
        }
        if (strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != strlen(id) ||
            strcmp(id, ".") == 0 || strcmp(id, "..") == 0 || port < 1 || port > 65535) {
            fprintf(stderr, "ID hoac cong TCP khong hop le: %s %d\n", id, port);
            fclose(f);
            return -1;
        }
        for (int i = 0; i < n_devices; i++) {
            if (strcmp(devices[i].id, id) == 0) {
                fprintf(stderr, "Trung ID thiet bi: %s\n", id);
                fclose(f);
                return -1;
            }
        }
        dev_init(&devices[n_devices], t, id, pass, port);
        devices[n_devices++].plot = plot;
    }
    fclose(f);
    return n_devices > 0 ? 0 : -1;
}

static int open_udp(int port){
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return -1;
    // Cho phep nhieu tien trinh mo phong cung nghe 1 cong quet
    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void handle_scan(int udp){
    char buf[MAX_LINE + 1], reply[256];
    struct sockaddr_in from;
    socklen_t flen = sizeof(from);
    ssize_t n = recvfrom(udp, buf, MAX_LINE, 0, (struct sockaddr *)&from, &flen);
    if (n <= 0) return;
    buf[n] = '\0';
    buf[strcspn(buf, "\r\n")] = '\0';

    char app[64];
    if (sscanf(buf, "SCAN %63s", app) != 1) return;
    printf("Nhan yeu cau quet tu app %s (%s:%d)\n", app, inet_ntoa(from.sin_addr), ntohs(from.sin_port));
    for (int i = 0; i < n_devices; i++) {
        Device *d = &devices[i];
        int len = snprintf(reply, sizeof(reply), "DEVICE %s %s %d %s %s\r\n",
                           d->id, dev_type_name(d->type), d->port, d->power ? "ON" : "OFF",
                           d->plot->name[0] ? d->plot->name : "-");
        sendto(udp, reply, len, 0, (struct sockaddr *)&from, flen);
    }
}

static void accept_conn(Device *d){
    struct sockaddr_in addr;
    socklen_t alen = sizeof(addr);
    int fd = accept(d->listen_fd, (struct sockaddr *)&addr, &alen);
    if (fd < 0) return;
    // Server chi co 1 luong: gioi han thoi gian gui de client khong doc phan hoi khong lam treo ca vong lap
    // (toi da ~2 lan timeout: 1 lan send gui duoc 1 phan + 1 lan that bai, sau do ket noi bi dong)
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    for (int i = 0; i < MAX_CONNS; i++) {
        if (conns[i].fd < 0) {
            conns[i].fd = fd;
            conns[i].dev = (int)(d - devices);
            snprintf(conns[i].peer, sizeof(conns[i].peer), "%s:%d", inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
            sb_init(&conns[i].sb);
            return;
        }
    }
    send_linef(fd, "%d Thiet bi qua tai, thu lai sau", RC_SERVER_ERROR);
    close(fd);
}

static void close_conn(Conn *c){
    close(c->fd);
    c->fd = -1;
}

/* Doc du lieu moi, tach va xu ly tung dong lenh hoan chinh trong bo dem */
static void handle_conn(Conn *c){
    char line[MAX_LINE];
    int n = sb_fill(&c->sb, c->fd);
    if (n <= 0) {
        close_conn(c);
        return;
    }
    int r;
    while ((r = sb_getline(&c->sb, line, sizeof(line))) != 0) {
        if (r < 0) {
            send_linef(c->fd, "%d Thong diep qua dai", RC_BAD_REQUEST);
            continue;
        }
        if (dev_handle_command(&devices[c->dev], c->fd, line, c->peer)) {
            close_conn(c);
            return;
        }
    }
}

static long elapsed_ms(const struct timespec *start){
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - start->tv_sec) * 1000L + (now.tv_nsec - start->tv_nsec) / 1000000L;
}

static int lock_device(const Device *d){
    char path[128];
    snprintf(path, sizeof(path), "state/%s.lock", d->id);
    int fd = open(path, O_CREAT | O_RDWR, 0600);
    if (fd < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) return fd;
    int saved = errno;
    close(fd);
    errno = saved;
    return -1;
}

int main(int argc, char *argv[]){
    if (argc < 2) {
        fprintf(stderr, "Cach dung: %s <file_cau_hinh> [-s phut_mo_phong_moi_giay] [-p cong_quet]\n", argv[0]);
        return 1;
    }
    if ((mkdir("state", 0755) < 0 && errno != EEXIST) ||
        (mkdir("logs", 0755) < 0 && errno != EEXIST)) {
        perror("Khong tao duoc thu muc trang thai/log");
        return 1;
    }
    srand((unsigned)time(NULL) ^ (unsigned)getpid());

    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    g_start_tod = lt->tm_hour * 60 + lt->tm_min;

    if (load_config(argv[1]) < 0) {
        fprintf(stderr, "File cau hinh khong hop le\n");
        return 1;
    }
    for (int i = 2; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "-s") == 0) speed = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-p") == 0) scan_port = atoi(argv[i + 1]);
    }
    if (speed < 1) speed = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int udp = open_udp(scan_port);
    if (udp < 0) {
        perror("Khong mo duoc cong quet UDP");
        return 1;
    }
    int locks[MAX_DEVICES], acquired = 0;
    int result = 1;
    for (int i = 0; i < n_devices; i++) {
        locks[i] = lock_device(&devices[i]);
        if (locks[i] < 0) {
            fprintf(stderr, "Khong khoa duoc trang thai %s: %s\n", devices[i].id, strerror(errno));
            goto cleanup;
        }
        acquired++;
    }
    for (int i = 0; i < n_devices; i++) {
        Device *d = &devices[i];
        d->listen_fd = tcp_listen(d->port);
        if (d->listen_fd < 0) {
            fprintf(stderr, "Khong mo duoc cong TCP %d cho thiet bi %s\n", d->port, d->id);
            goto cleanup;
        }
    }
    for (int i = 0; i < n_devices; i++) {
        Device *d = &devices[i];
        // Khoi tao thong so: lay tu file trang thai neu da co, nguoc lai dung mac dinh
        if (dev_load_state(d) < 0 && (errno != ENOENT || dev_save_state(d) < 0)) {
            fprintf(stderr, "Khong khoi tao duoc trang thai %s: %s\n", d->id, strerror(errno));
            goto cleanup;
        }
    }
    int loaded_session = sim_session_load(devices, n_devices);
    if (loaded_session < 0 || (loaded_session > 0 && sim_session_save(devices, n_devices) < 0)) {
        perror("Khong khoi tao duoc phien mo phong");
        goto cleanup;
    }
    for (int i = 0; i < n_devices; i++) {
        Device *d = &devices[i];
        dev_open_log(d);
        printf("Vuon %-12s thiet bi %-10s loai %-10s cong TCP %d (%s)\n", d->plot->name[0] ? d->plot->name : "-",
               d->id, dev_type_name(d->type), d->port, d->power ? "BAT" : "TAT");
        dev_log(d, "Khoi dong thiet bi");
    }
    for (int i = 0; i < MAX_CONNS; i++) conns[i].fd = -1;
    printf("Nghe quet tren UDP %d, toc do mo phong %d phut/giay. Ctrl+C de dung.\n", scan_port, speed);

    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    long initial_minute = g_sim_min, last_checkpoint_ms = 0;

    struct pollfd pfds[1 + MAX_DEVICES + MAX_CONNS];
    int owner[1 + MAX_DEVICES + MAX_CONNS];   // vi tri trong conns[] cua tung pollfd ket noi
    result = 0;

    while (running) {
        int nfds = 0;
        pfds[nfds].fd = udp;
        pfds[nfds++].events = POLLIN;
        for (int i = 0; i < n_devices; i++) {
            pfds[nfds].fd = devices[i].listen_fd;
            pfds[nfds++].events = POLLIN;
        }
        int first_conn = nfds;
        for (int i = 0; i < MAX_CONNS; i++) {
            if (conns[i].fd < 0) continue;
            owner[nfds] = i;
            pfds[nfds].fd = conns[i].fd;
            pfds[nfds++].events = POLLIN;
        }

        int ready = poll(pfds, nfds, 200);
        if (ready < 0 && errno != EINTR) {
            perror("poll");
            result = 1;
            break;
        }

        // Tien dong ho mo phong theo thoi gian thuc
        long elapsed = elapsed_ms(&start);
        long target = initial_minute + elapsed * speed / 1000;
        while (g_sim_min < target) {
            g_sim_min++;
            for (int i = 0; i < g_nplots; i++) env_tick(&g_plots[i].env);
            for (int i = 0; i < n_devices; i++) dev_tick(&devices[i]);
        }
        if (ready > 0) {
            if (pfds[0].revents & POLLIN) handle_scan(udp);
            for (int i = 0; i < n_devices; i++)
                if (pfds[1 + i].revents & POLLIN) accept_conn(&devices[i]);
            for (int i = first_conn; i < nfds; i++)
                if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) handle_conn(&conns[owner[i]]);
        }
        if (elapsed - last_checkpoint_ms >= CHECKPOINT_MS) {
            if (sim_session_save(devices, n_devices) < 0) perror("Khong luu duoc phien mo phong");
            last_checkpoint_ms = elapsed;
        }
    }

    printf("\nDang dung mo phong...\n");
    for (int i = 0; i < MAX_CONNS; i++)
        if (conns[i].fd >= 0) close(conns[i].fd);
    for (int i = 0; i < n_devices; i++) dev_log(&devices[i], "Tat chuong trinh mo phong");
    if (sim_session_save(devices, n_devices) < 0) {
        perror("Khong luu duoc phien mo phong");
        result = 1;
    }
cleanup:
    for (int i = 0; i < n_devices; i++) {
        if (devices[i].listen_fd >= 0) close(devices[i].listen_fd);
        if (devices[i].logf) fclose(devices[i].logf);
    }
    while (acquired > 0) close(locks[--acquired]);
    close(udp);
    return result;
}
