/*
 * Kiem thu chiu tai cho chuong trinh mo phong thiet bi (garden_sim).
 *
 * Cac kich ban:
 *   1. Ket noi ben vung  : C client dong thoi, moi client giu 1 ket noi va gui R lenh
 *                          (70% INFO, 20% SET, 10% RUN)
 *   2. Ket noi ngan       : moi lenh 1 ket noi moi (dung cach controller lam viec)
 *   3. Nhieu ket noi      : mo K ket noi cung luc, tat ca cung xac thuc
 *   4. Pipeline           : 1 ket noi gui N lenh lien tiep trong 1 lan gui
 *   5. Quet UDP           : nhieu luong quet dong thoi, dem ti le mat goi
 *   6. Client cham        : 1 client gui rat nhieu LOG ma khong doc; server phai
 *                           tu ngat client do va van phuc vu client khac
 *
 * Cach dung: load_test -p port1,port2,... [-H host] [-s scan_port] [-w password]
 *                      [-c clients] [-r requests] [-k conns] [-n pipeline]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "net.h"
#include "protocol.h"

#define MAX_DEV 16

static const char *g_host = "127.0.0.1";
static int g_ports[MAX_DEV], g_ndev = 0;
static int g_scan_port = DEFAULT_SCAN_PORT;
static const char *g_pass = "123456";
static int g_clients = 200, g_requests = 500, g_conns = 800, g_pipeline = 2000;
static int g_scan_threads = 20, g_scans = 50;
static int g_failed = 0;

static double now_ms(void){
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* ===================== Thong ke ===================== */

typedef struct {
    double *lat;
    long n, cap;
    long ok, err;
} Stats;

static void st_add(Stats *s, double ms, int ok){
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 1024;
        s->lat = realloc(s->lat, s->cap * sizeof(double));
    }
    s->lat[s->n++] = ms;
    if (ok) s->ok++;
    else s->err++;
}

static void st_merge(Stats *dst, const Stats *src){
    for (long i = 0; i < src->n; i++) st_add(dst, src->lat[i], 1);
    dst->ok += src->ok - src->n;     // st_add vua cong n lan ok, chinh lai cho dung
    dst->err += src->err;
}

static int cmp_double(const void *a, const void *b){
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void print_header(void){
    printf("%-22s %8s %6s %9s %10s %8s %8s %8s %8s\n",
           "Kich ban", "Yeu cau", "Loi", "Thoi gian", "Thong luong", "TB(ms)", "p95(ms)", "p99(ms)", "Max(ms)");
    printf("%.*s\n", 96, "------------------------------------------------------------------------------------------------");
}

static void st_report(const char *name, Stats *s, double elapsed_ms){
    double sum = 0;
    qsort(s->lat, s->n, sizeof(double), cmp_double);
    for (long i = 0; i < s->n; i++) sum += s->lat[i];
    double p95 = s->n ? s->lat[(long)(s->n * 0.95)] : 0;
    double p99 = s->n ? s->lat[(long)(s->n * 0.99)] : 0;
    double mx = s->n ? s->lat[s->n - 1] : 0;
    printf("%-22s %8ld %6ld %8.2fs %8.0f/s %8.2f %8.2f %8.2f %8.2f\n", name, s->ok + s->err, s->err,
           elapsed_ms / 1000, (s->ok + s->err) / (elapsed_ms / 1000), s->n ? sum / s->n : 0, p95, p99, mx);
    fflush(stdout);
    if (s->err) g_failed++;
    free(s->lat);
    memset(s, 0, sizeof(*s));
}

/* ===================== Giao tiep ===================== */

static int g_reported = 0;

/* In ra loi dau tien gap phai de de chan doan */
static void report_error(const char *cmd, const char *resp){
    if (__atomic_exchange_n(&g_reported, 1, __ATOMIC_SEQ_CST) == 0)
        fprintf(stderr, "   [loi dau tien] lenh \"%.40s\" -> \"%.80s\"\n", cmd, resp);
}

static int request(int fd, StreamBuf *sb, const char *cmd, char *resp, size_t sz){
    int code = -1;
    if (send_linef(fd, "%s", cmd) == 0 && recv_line(fd, sb, resp, sz, 10000) == 1) code = atoi(resp);
    else snprintf(resp, sz, "(mat ket noi / het thoi gian: %s)", strerror(errno));
    if (code != RC_OK && code != RC_LIST) report_error(cmd, resp);
    return code;
}

/* Ket noi + xac thuc. Tra ve fd, token va loai thiet bi */
static int open_session(int port, const char *app, char *token, char *type, StreamBuf *sb){
    char cmd[128], resp[MAX_LINE];
    int fd = tcp_connect(g_host, port, 5000);
    if (fd < 0) return -1;
    sb_init(sb);
    snprintf(cmd, sizeof(cmd), "CONNECT %s %s", app, g_pass);
    if (request(fd, sb, cmd, resp, sizeof(resp)) != RC_OK ||
        sscanf(resp, "%*d %31s %*s %15s", token, type) != 2) {
        close(fd);
        return -1;
    }
    return fd;
}

static void build_command(int r, const char *tok, const char *type, char *cmd, size_t sz){
    int k = r % 10;
    if (k < 7) {
        snprintf(cmd, sz, "INFO %s", tok);
    } else if (k < 9) {
        const char *p = strcmp(type, TYPE_SENSOR) == 0 ? "interval=30"
                      : strcmp(type, TYPE_PUMP) == 0 ? "vol=10"
                      : strcmp(type, TYPE_FERTILIZER) == 0 ? "vol=5" : "watt=100";
        snprintf(cmd, sz, "SET %s %s", tok, p);
    } else {
        const char *a = strcmp(type, TYPE_SENSOR) == 0 ? "" : strcmp(type, TYPE_LIGHT) == 0 ? "0" : "0.1";
        snprintf(cmd, sz, "RUN %s %s", tok, a);
    }
}

/* ===================== Kich ban 1, 2: nhieu client dong thoi ===================== */

typedef struct {
    int id;
    Stats st;
} Worker;

static void *w_persistent(void *p){
    Worker *w = p;
    StreamBuf sb;
    char app[32], tok[32], type[16], cmd[128], resp[MAX_LINE];
    snprintf(app, sizeof(app), "LOAD-P%d", w->id);
    int fd = open_session(g_ports[w->id % g_ndev], app, tok, type, &sb);
    if (fd < 0) {
        w->st.err += g_requests;
        return NULL;
    }
    for (int r = 0; r < g_requests; r++) {
        build_command(r + w->id, tok, type, cmd, sizeof(cmd));
        double t0 = now_ms();
        int code = request(fd, &sb, cmd, resp, sizeof(resp));
        st_add(&w->st, now_ms() - t0, code == RC_OK);
    }
    send_linef(fd, "QUIT");
    close(fd);
    return NULL;
}

static void *w_short(void *p){
    Worker *w = p;
    StreamBuf sb;
    char app[32], tok[32], type[16], cmd[128], resp[MAX_LINE];
    int port = g_ports[w->id % g_ndev], n = g_requests / 5;
    snprintf(app, sizeof(app), "LOAD-S%d", w->id);
    int fd = open_session(port, app, tok, type, &sb);
    if (fd < 0) {
        w->st.err += n;
        return NULL;
    }
    close(fd);
    snprintf(cmd, sizeof(cmd), "INFO %s", tok);
    for (int r = 0; r < n; r++) {
        double t0 = now_ms();
        int code = -1;
        fd = tcp_connect(g_host, port, 5000);
        if (fd >= 0) {
            sb_init(&sb);
            code = request(fd, &sb, cmd, resp, sizeof(resp));
            send_linef(fd, "QUIT");
            close(fd);
        }
        st_add(&w->st, now_ms() - t0, code == RC_OK);
    }
    return NULL;
}

static void run_workers(const char *name, void *(*fn)(void *)){
    Worker *ws = calloc(g_clients, sizeof(Worker));
    pthread_t *th = calloc(g_clients, sizeof(pthread_t));
    Stats total = { 0 };
    double t0 = now_ms();
    for (int i = 0; i < g_clients; i++) {
        ws[i].id = i;
        pthread_create(&th[i], NULL, fn, &ws[i]);
    }
    for (int i = 0; i < g_clients; i++) {
        pthread_join(th[i], NULL);
        st_merge(&total, &ws[i].st);
        free(ws[i].st.lat);
    }
    st_report(name, &total, now_ms() - t0);
    free(ws);
    free(th);
}

/* ===================== Kich ban 3: nhieu ket noi dong thoi ===================== */

static void scenario_many_connections(void){
    int *fds = calloc(g_conns, sizeof(int));
    StreamBuf *sbs = calloc(g_conns, sizeof(StreamBuf));
    char cmd[128], resp[MAX_LINE];
    Stats st = { 0 };
    double t0 = now_ms();

    for (int i = 0; i < g_conns; i++) {
        fds[i] = tcp_connect(g_host, g_ports[i % g_ndev], 5000);
        sb_init(&sbs[i]);
    }
    // Tat ca ket noi deu dang mo; gui lenh xac thuc tren tat ca roi moi doc
    double ts = now_ms();
    for (int i = 0; i < g_conns; i++) {
        snprintf(cmd, sizeof(cmd), "CONNECT LOAD-K%d %s", i, g_pass);
        if (fds[i] >= 0) send_linef(fds[i], "%s", cmd);
    }
    for (int i = 0; i < g_conns; i++) {
        int ok = fds[i] >= 0 && recv_line(fds[i], &sbs[i], resp, sizeof(resp), 10000) == 1 &&
                 atoi(resp) == RC_OK;
        st_add(&st, now_ms() - ts, ok);
    }
    for (int i = 0; i < g_conns; i++)
        if (fds[i] >= 0) close(fds[i]);
    st_report("3. Nhieu ket noi", &st, now_ms() - t0);
    free(fds);
    free(sbs);
}

/* ===================== Kich ban 4: pipeline ===================== */

static void scenario_pipeline(void){
    StreamBuf sb;
    char tok[32], type[16], resp[MAX_LINE];
    Stats st = { 0 };
    int fd = open_session(g_ports[0], "LOAD-PIPE", tok, type, &sb);
    if (fd < 0) {
        st.err = g_pipeline;
        st_report("4. Pipeline", &st, 1);
        return;
    }
    // Ghep N lenh vao 1 bo dem va gui 1 lan: server phai tach dung tung dong
    size_t per = strlen("INFO ") + strlen(tok) + 2;
    char *buf = malloc(per * g_pipeline + 1), *p = buf;
    for (int i = 0; i < g_pipeline; i++) p += sprintf(p, "INFO %s\r\n", tok);

    double t0 = now_ms();
    send_all(fd, buf, p - buf);
    for (int i = 0; i < g_pipeline; i++) {
        int ok = recv_line(fd, &sb, resp, sizeof(resp), 10000) == 1 && strncmp(resp, "200 id=", 7) == 0;
        st_add(&st, now_ms() - t0, ok);
    }
    st_report("4. Pipeline", &st, now_ms() - t0);
    free(buf);
    close(fd);
}

/* ===================== Kich ban 5: quet UDP ===================== */

static void *w_scan(void *p){
    Worker *w = p;
    char msg[64], buf[256];
    int u = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in dst = { .sin_family = AF_INET, .sin_port = htons(g_scan_port) };
    inet_pton(AF_INET, g_host, &dst.sin_addr);
    int len = snprintf(msg, sizeof(msg), "SCAN LOAD-U%d\r\n", w->id);

    for (int s = 0; s < g_scans; s++) {
        double t0 = now_ms();
        sendto(u, msg, len, 0, (struct sockaddr *)&dst, sizeof(dst));
        int got = 0;
        while (got < g_ndev) {
            struct pollfd pfd = { .fd = u, .events = POLLIN };
            if (poll(&pfd, 1, 1000) <= 0) break;
            if (recv(u, buf, sizeof(buf), 0) > 0 && strncmp(buf, "DEVICE ", 7) == 0) got++;
        }
        // Moi lan quet phai nhan du phan hoi tu tat ca thiet bi
        st_add(&w->st, now_ms() - t0, got == g_ndev);
    }
    close(u);
    return NULL;
}

static void scenario_scan(void){
    int saved = g_clients;
    g_clients = g_scan_threads;
    run_workers("5. Quet UDP", w_scan);
    g_clients = saved;
}

/* ===================== Kich ban 6: client cham ===================== */

static void scenario_slow_client(void){
    StreamBuf sb, vsb;
    char tok[32], vtok[32], type[16], cmd[128], resp[MAX_LINE];
    Stats st = { 0 };

    int slow = open_session(g_ports[1 % g_ndev], "LOAD-SLOW", tok, type, &sb);
    int victim = open_session(g_ports[0], "LOAD-VICTIM", vtok, type, &vsb);
    if (slow < 0 || victim < 0) {
        st.err = 1;
        st_report("6. Client cham", &st, 1);
        return;
    }
    // Thu nho bo dem nhan de nhanh day: client cham gui lien tuc LOG nhung khong doc
    int small = 4096;
    setsockopt(slow, SOL_SOCKET, SO_RCVBUF, &small, sizeof(small));
    snprintf(cmd, sizeof(cmd), "LOG %s 200\r\n", tok);
    size_t clen = strlen(cmd);
    int sent = 0;
    for (int i = 0; i < 2000; i++, sent++)
        if (send(slow, cmd, clen, MSG_NOSIGNAL | MSG_DONTWAIT) < 0) break;

    // Trong luc do client binh thuong van phai duoc phuc vu
    double t0 = now_ms();
    snprintf(cmd, sizeof(cmd), "INFO %s", vtok);
    for (int i = 0; i < 40; i++) {
        double t = now_ms();
        int code = request(victim, &vsb, cmd, resp, sizeof(resp));
        st_add(&st, now_ms() - t, code == RC_OK);
        usleep(50000);
    }

    // Server phai da bo client cham: gio client doc lai thi chi nhan duoc phan da gui truoc khi
    // bi ngat, it hon han so du lieu ma `sent` lenh LOG (moi lenh >= 200 dong) le ra phai tra ve
    char drain[65536];
    long received = 0;
    while (1) {
        struct pollfd pfd = { .fd = slow, .events = POLLIN };
        if (poll(&pfd, 1, 1000) <= 0) break;
        ssize_t n = recv(slow, drain, sizeof(drain), 0);
        if (n <= 0) break;
        received += n;
    }
    long expected = (long)sent * 200 * 20;
    int closed = received < expected / 2;
    if (!closed) st_add(&st, 0, 0);
    double mx = 0;
    for (long i = 0; i < st.n; i++)
        if (st.lat[i] > mx) mx = st.lat[i];
    // Thoi gian tre toi da cho phep: 2 x SO_SNDTIMEO (1s) + du phong
    if (mx > 3000) st_add(&st, mx, 0);
    st_report("6. Client cham", &st, now_ms() - t0);
    printf("   -> server %s ngat client cham (nhan %ld KB / yeu cau >= %ld KB); "
           "do tre lon nhat cua client khac: %.0f ms\n", closed ? "DA" : "KHONG", received / 1024,
           expected / 1024, mx);
    close(slow);
    close(victim);
}

/* ===================== main ===================== */

static void parse_ports(char *s){
    for (char *p = strtok(s, ","); p && g_ndev < MAX_DEV; p = strtok(NULL, ","))
        g_ports[g_ndev++] = atoi(p);
}

int main(int argc, char *argv[]){
    int opt;
    while ((opt = getopt(argc, argv, "H:p:s:w:c:r:k:n:")) != -1) {
        switch (opt) {
        case 'H': g_host = optarg; break;
        case 'p': parse_ports(optarg); break;
        case 's': g_scan_port = atoi(optarg); break;
        case 'w': g_pass = optarg; break;
        case 'c': g_clients = atoi(optarg); break;
        case 'r': g_requests = atoi(optarg); break;
        case 'k': g_conns = atoi(optarg); break;
        case 'n': g_pipeline = atoi(optarg); break;
        default:
            fprintf(stderr, "Cach dung: %s -p port1,port2 [-H host] [-s scan_port] [-w password] "
                            "[-c clients] [-r requests] [-k conns] [-n pipeline]\n", argv[0]);
            return 2;
        }
    }
    if (g_ndev == 0) {
        fprintf(stderr, "Can it nhat 1 cong thiet bi (-p)\n");
        return 2;
    }
    struct rlimit rl;
    getrlimit(RLIMIT_NOFILE, &rl);
    rl.rlim_cur = rl.rlim_max;
    setrlimit(RLIMIT_NOFILE, &rl);

    printf("Kiem thu chiu tai: %s, %d thiet bi, %d client x %d lenh, %d ket noi dong thoi, pipeline %d\n\n",
           g_host, g_ndev, g_clients, g_requests, g_conns, g_pipeline);
    print_header();
    run_workers("1. Ket noi ben vung", w_persistent);
    run_workers("2. Ket noi ngan", w_short);
    scenario_many_connections();
    scenario_pipeline();
    scenario_scan();
    scenario_slow_client();

    printf("\n==> %s\n", g_failed ? "CO KICH BAN THAT BAI" : "TAT CA KICH BAN DAT (0 loi)");
    return g_failed ? 1 : 0;
}
