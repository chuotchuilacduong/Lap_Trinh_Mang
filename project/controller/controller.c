/*
 * Chuong trinh dieu khien cho nguoi dung.
 *
 * - Moi ban cai dat co 1 App ID ngau nhien (luu trong <data>/app_id).
 * - Quan ly vuon cay, quet thiet bi bang UDP broadcast, ket noi bang mat khau
 *   de lay token, sau do moi lenh dieu khien deu gui kem token.
 * - Moi lan gui lenh mo 1 ket noi TCP toi thiet bi, gui lenh, doc phan hoi roi dong.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <termios.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "protocol.h"
#include "controller_ui.h"
#include "device_menu.h"
#include "atomic_file.h"

#define SCAN_TIMEOUT_MS 2000

static char g_app_id[32];
static char g_data_dir[200] = "data";
static char g_bcast[64] = "255.255.255.255";
static int g_scan_port = DEFAULT_SCAN_PORT;

int save_store_checked(void){
    if (store_save() == 0) return 0;
    if (errno == ESTALE)
        printf("Khong luu: du lieu da duoc controller khac thay doi. Thay doi hien tai chi o bo nho; sao luu ghi chu, khoi dong lai va ap dung lai.\n");
    else if (errno == EWOULDBLOCK || errno == EAGAIN)
        printf("Khong luu: controller khac dang ghi du lieu. Hay thu lai.\n");
    else
        printf("Khong luu duoc du lieu: %s. Thay doi chi o bo nho.\n", strerror(errno));
    return -1;
}

/* ===================== Nhap lieu ===================== */

int read_line(const char *prompt, char *buf, size_t sz){
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(buf, sz, stdin) == NULL) {
        printf("\n");
        exit(0);
    }
    if (strpbrk(buf, "\r\n") == NULL) {
        int next = getchar();
        if (next == '\r') next = getchar();
        if (next != '\n' && next != EOF) {
            while (next != '\n' && next != EOF) next = getchar();
            buf[0] = '\0';
            printf("Du lieu nhap qua dai, hay thu lai.\n");
            return -1;
        }
    }
    buf[strcspn(buf, "\r\n")] = '\0';
    // bo khoang trang dau/cuoi
    char *p = buf + strspn(buf, " \t");
    memmove(buf, p, strlen(p) + 1);
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = '\0';
    return (int)n;
}

/* Tra ve def neu bo trong, -1 neu khong phai so */
int read_int(const char *prompt, int def){
    char buf[64], *end;
    int n = read_line(prompt, buf, sizeof(buf));
    if (n <= 0) return n == 0 ? def : -1;
    errno = 0;
    long v = strtol(buf, &end, 10);
    return *end == '\0' && errno != ERANGE && v >= INT_MIN && v <= INT_MAX ? (int)v : -1;
}

void read_password(const char *prompt, char *buf, size_t sz){
    struct termios old, noecho;
    int tty = isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &old) == 0;
    if (tty) {
        noecho = old;
        noecho.c_lflag &= ~ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &noecho);
    }
    read_line(prompt, buf, sz);
    if (tty) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &old);
        printf("\n");
    }
}

int valid_word(const char *s){
    return s[0] != '\0' && strpbrk(s, " \t|") == NULL;
}

void pause_enter(void){
    char buf[8];
    read_line("\n(Nhan Enter de tiep tuc)", buf, sizeof(buf));
}

/* ===================== Chon thiet bi / vuon ===================== */

void print_device_table(const char *garden){
    printf("%-4s %-12s %-12s %-11s %-22s %s\n", "STT", "Vuon", "ID", "Loai", "Dia chi", "Ket noi");
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (garden && strcmp(d->garden, garden) != 0) continue;
        char addr[80];
        snprintf(addr, sizeof(addr), "%s:%d", d->ip, d->port);
        printf("%-4d %-12s %-12s %-11s %-22s %s\n", i + 1, d->garden, d->id, d->type, addr,
               d->token[0] ? "Da xac thuc" : "Chua");
    }
}

CDevice *choose_device(void){
    if (g_ndevices == 0) {
        printf("Chua co thiet bi nao. Hay quet va them thiet bi vao vuon truoc.\n");
        return NULL;
    }
    print_device_table(NULL);
    int k = read_int("Chon thiet bi (0 = huy): ", 0);
    if (k < 1 || k > g_ndevices) return NULL;
    return &g_devices[k - 1];
}

int do_connect(CDevice *d){
    char pass[64], msg[MAX_LINE];
    read_password("Mat khau thiet bi: ", pass, sizeof(pass));
    if (!valid_word(pass)) {
        printf("Mat khau khong hop le\n");
        return -1;
    }
    int code = device_call(d, msg, sizeof(msg), "CONNECT %s %s", g_app_id, pass);
    if (code != RC_OK) {
        print_result(code, msg);
        return -1;
    }
    char token[40], id[32], type[16];
    if (sscanf(msg, "%39s %31s %15s", token, id, type) != 3) {
        printf("Phan hoi khong hop le: %s\n", msg);
        return -1;
    }
    if (strcmp(id, d->id) != 0) {
        printf("Canh bao: dia chi nay hien la thiet bi %s, khong phai %s\n", id, d->id);
        return -1;
    }
    snprintf(d->token, sizeof(d->token), "%s", token);
    save_store_checked();
    printf("Ket noi thanh cong toi %s (%s). Token: %s\n", d->id, type, token);
    return 0;
}

/* ===================== Quet thiet bi ===================== */

typedef struct {
    char id[32], type[16], ip[64], power[8];
    int port;
} Found;

static void menu_scan(void){
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        perror("socket");
        return;
    }
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(g_scan_port);
    inet_pton(AF_INET, g_bcast, &dst.sin_addr);

    char msg[MAX_LINE];
    int len = snprintf(msg, sizeof(msg), "SCAN %s\r\n", g_app_id);
    if (sendto(s, msg, len, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) {
        perror("Gui yeu cau quet that bai");
        close(s);
        return;
    }
    printf("Dang quet thiet bi (%s:%d)...\n", g_bcast, g_scan_port);

    Found found[64];
    int nf = 0;
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    while (1) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        int left = SCAN_TIMEOUT_MS - (int)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
        if (left <= 0) break;
        struct pollfd pfd = { .fd = s, .events = POLLIN };
        if (poll(&pfd, 1, left) <= 0) break;

        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(s, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&from, &flen);
        if (n <= 0) continue;
        msg[n] = '\0';

        Found f;
        if (sscanf(msg, "DEVICE %31s %15s %d %7s", f.id, f.type, &f.port, f.power) != 4) continue;
        inet_ntop(AF_INET, &from.sin_addr, f.ip, sizeof(f.ip));
        int dup = 0;
        for (int i = 0; i < nf; i++)
            if (strcmp(found[i].id, f.id) == 0) dup = 1;
        if (!dup && nf < 64) found[nf++] = f;
    }
    close(s);

    if (nf == 0) {
        printf("Khong tim thay thiet bi nao.\n");
        return;
    }
    printf("\nTim thay %d thiet bi:\n", nf);
    printf("%-4s %-12s %-11s %-22s %-6s %s\n", "STT", "ID", "Loai", "Dia chi", "Nguon", "Trong vuon");
    for (int i = 0; i < nf; i++) {
        char addr[80];
        snprintf(addr, sizeof(addr), "%s:%d", found[i].ip, found[i].port);
        CDevice *known = store_find_device(found[i].id);
        printf("%-4d %-12s %-11s %-22s %-6s %s\n", i + 1, found[i].id, found[i].type, addr, found[i].power,
               known ? known->garden : "(moi)");
        // Cap nhat dia chi neu thiet bi da biet doi IP/cong
        if (known && (strcmp(known->ip, found[i].ip) != 0 || known->port != found[i].port)) {
            store_add_device(known->garden, known->id, found[i].type, found[i].ip, found[i].port);
            save_store_checked();
        }
    }

    while (1) {
        int k = read_int("\nThem thiet bi so may vao vuon (0 = xong): ", 0);
        if (k == 0) break;
        if (k < 1 || k > nf) {
            printf("So thu tu khong hop le\n");
            continue;
        }
        Garden *g = choose_garden(1);
        if (g == NULL) continue;
        Found *f = &found[k - 1];
        if (store_add_device(g->name, f->id, f->type, f->ip, f->port) == NULL) {
            printf("Danh sach thiet bi da day\n");
            continue;
        }
        save_store_checked();
        printf("Da them %s (%s) vao vuon %s\n", f->id, f->type, g->name);
    }
}

/* ===================== Khoi dong ===================== */

static int write_app_id(FILE *f, const void *app){
    return fprintf(f, "%s\n", (const char *)app) < 0 ? -1 : 0;
}

static int load_app_id(void){
    char path[256], lock_path[256];
    snprintf(path, sizeof(path), "%s/app_id", g_data_dir);
    snprintf(lock_path, sizeof(lock_path), "%s/app_id.lock", g_data_dir);
    int lock = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (lock < 0) return -1;
    int result = -1;
    if (flock(lock, LOCK_EX) < 0) goto done;
    FILE *f = fopen(path, "r");
    if (f) {
        int read_id = fscanf(f, "%31s", g_app_id);
        int read_error = ferror(f);
        if (fclose(f) < 0 || read_error) goto done;
        if (read_id == 1) {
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
    snprintf(g_app_id, sizeof(g_app_id), "APP-%02X%02X%02X%02X", raw[0], raw[1], raw[2], raw[3]);

    result = atomic_write_file(path, write_app_id, g_app_id);
done:;
    int saved = errno;
    close(lock);
    errno = saved;
    return result;
}

int main(int argc, char *argv[]){
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "-b") == 0) snprintf(g_bcast, sizeof(g_bcast), "%s", argv[i + 1]);
        else if (strcmp(argv[i], "-p") == 0) g_scan_port = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-d") == 0) snprintf(g_data_dir, sizeof(g_data_dir), "%s", argv[i + 1]);
        else {
            fprintf(stderr, "Cach dung: %s [-b dia_chi_broadcast] [-p cong_quet] [-d thu_muc_du_lieu]\n", argv[0]);
            return 1;
        }
    }
    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    if ((mkdir(g_data_dir, 0755) < 0 && errno != EEXIST) || load_app_id() < 0) {
        perror("Khong khoi tao duoc App ID");
        return 1;
    }

    char path[256];
    snprintf(path, sizeof(path), "%s/gardens.txt", g_data_dir);
    if (store_load(path) < 0 && errno != ENOENT) {
        perror("Khong doc duoc danh sach vuon");
        return 1;
    }

    while (1) {
        printf("\n===== DIEU KHIEN VUON CAY TU DONG  (App ID: %s) =====\n"
               " 1. Quan ly vuon cay\n"
               " 2. Quet thiet bi\n"
               " 3. Ket noi thiet bi\n"
               " 4. Doi mat khau thiet bi\n"
               " 5. Bat / tat thiet bi\n"
               " 6. Thiet lap thong so\n"
               " 7. Dieu khien truc tiep (bom nuoc, bon phan, bat den)\n"
               " 8. Xem thong tin thiet bi\n"
               " 9. Xem log hoat dong thiet bi\n"
               " 0. Thoat\n", g_app_id);
        int c = read_int("Lua chon: ", -1);
        switch (c) {
        case 0: return 0;
        case 1: menu_gardens(); continue;
        case 2: menu_scan(); break;
        case 3: menu_connect(); break;
        case 4: menu_change_password(); break;
        case 5: menu_power(); break;
        case 6: menu_set_params(); break;
        case 7: menu_direct_control(); break;
        case 8: menu_info(); break;
        case 9: menu_log(); break;
        default: printf("Lua chon khong hop le\n"); continue;
        }
        pause_enter();
    }
}
