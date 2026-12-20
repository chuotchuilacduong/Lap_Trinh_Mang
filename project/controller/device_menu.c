#include "device_menu.h"
#include "controller_ui.h"
#include "net.h"
#include "protocol.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define REPLY_TIMEOUT_MS 5000

/* ===================== Giao tiep voi thiet bi ===================== */

typedef struct {
    int fd;
    StreamBuf sb;
} Link;

static int link_open(CDevice *d, Link *l){
    l->fd = tcp_connect(d->ip, d->port, 3000);
    if (l->fd < 0) {
        printf("Khong ket noi duoc toi thiet bi %s (%s:%d)\n", d->id, d->ip, d->port);
        return -1;
    }
    sb_init(&l->sb);
    return 0;
}

static void link_close(Link *l){
    send_linef(l->fd, "QUIT");
    close(l->fd);
}

/* Gui 1 lenh, doc dong trang thai. Tra ve ma phan hoi, msg = phan noi dung sau ma */
static int link_request(Link *l, char *msg, size_t sz, const char *cmd){
    char line[MAX_LINE];
    if (send_linef(l->fd, "%s", cmd) < 0 || recv_line(l->fd, &l->sb, line, sizeof(line), REPLY_TIMEOUT_MS) != 1) {
        snprintf(msg, sz, "Mat ket noi hoac thiet bi khong phan hoi");
        return -1;
    }
    char *sp = strchr(line, ' ');
    snprintf(msg, sz, "%s", sp ? sp + 1 : "");
    return atoi(line);
}

static void handle_unauthorized(CDevice *d){
    d->token[0] = '\0';
    save_store_checked();
    printf("Token khong con hieu luc (mat khau da doi hoac thiet bi khoi dong lai). Hay ket noi lai.\n");
}

/* Mo ket noi, gui 1 lenh, dong ket noi */
int device_call(CDevice *d, char *msg, size_t sz, const char *fmt, ...){
    char cmd[MAX_LINE];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);

    Link l;
    if (link_open(d, &l) < 0) {
        snprintf(msg, sz, "Khong ket noi duoc toi thiet bi %s", d->id);
        return -1;
    }
    int code = link_request(&l, msg, sz, cmd);
    link_close(&l);
    if (code == RC_UNAUTHORIZED) handle_unauthorized(d);
    return code;
}

void print_result(int code, const char *msg){
    if (code < 0) printf("Loi: %s\n", msg);
    else if (code == RC_OK) printf("Thanh cong: %s\n", msg);
    else if (code != RC_UNAUTHORIZED) printf("That bai (%d): %s\n", code, msg);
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

/* Ten hien thi cua cac khoa; type = NULL ap dung cho moi loai */
static const struct {
    const char *type, *key, *label;
} LABELS[] = {
    { NULL, "id", "ID thiet bi" },
    { NULL, "type", "Loai" },
    { NULL, "power", "Nguon" },
    { NULL, "day", "Ngay (mo phong)" },
    { NULL, "time", "Gio (mo phong)" },
    { NULL, "interval", "Chu ky ghi nhan T (phut)" },
    { NULL, "last_record", "Lan ghi nhan gan nhat" },
    { NULL, "humidity", "Do am dat (%)" },
    { NULL, "n", "Dam N (mg/kg)" },
    { NULL, "p", "Lan P (mg/kg)" },
    { NULL, "k", "Kali K (mg/kg)" },
    { NULL, "hmin", "Nguong do am toi thieu Hmin (%)" },
    { NULL, "hmax", "Nguong do am toi da Hmax (%)" },
    { TYPE_PUMP, "vol", "Luong nuoc moi lan tuoi V (lit)" },
    { TYPE_PUMP, "times", "Lich tuoi co dinh" },
    { NULL, "total_water", "Tong nuoc da tuoi (lit)" },
    { NULL, "nmin", "Nguong dam toi thieu Nmin" },
    { NULL, "pmin", "Nguong lan toi thieu Pmin" },
    { NULL, "kmin", "Nguong kali toi thieu Kmin" },
    { NULL, "conc", "Nong do phan bon C (g/lit)" },
    { TYPE_FERTILIZER, "vol", "Luong nuoc hoa phan V (lit)" },
    { NULL, "total_fert", "Tong phan da bon (g)" },
    { NULL, "watt", "Cong suat den P (W)" },
    { TYPE_LIGHT, "times", "Lich chieu sang" },
    { NULL, "light", "Trang thai den" },
    { NULL, "manual_min", "Bat thu cong con lai (phut)" },
    { NULL, "energy_wh", "Dien nang tieu thu (Wh)" },
};

const char *label_of(const char *type, const char *key){
    for (size_t i = 0; i < sizeof(LABELS) / sizeof(LABELS[0]); i++)
        if (strcmp(LABELS[i].key, key) == 0 && (LABELS[i].type == NULL || strcmp(LABELS[i].type, type) == 0))
            return LABELS[i].label;
    return key;
}

/* Thong so co the thiet lap cho tung loai thiet bi */
static const struct {
    const char *type, *key, *hint;
} PARAMS[] = {
    { TYPE_SENSOR, "interval", "1-1440" },
    { TYPE_PUMP, "hmin", "0-100" },
    { TYPE_PUMP, "hmax", "0-100" },
    { TYPE_PUMP, "vol", "0.1-1000" },
    { TYPE_PUMP, "times", "HH:MM,HH:MM hoac none" },
    { TYPE_FERTILIZER, "nmin", ">= 0" },
    { TYPE_FERTILIZER, "pmin", ">= 0" },
    { TYPE_FERTILIZER, "kmin", ">= 0" },
    { TYPE_FERTILIZER, "conc", "0.1-100" },
    { TYPE_FERTILIZER, "vol", "0.1-1000" },
    { TYPE_LIGHT, "watt", "1-10000" },
    { TYPE_LIGHT, "times", "HH:MM-HH:MM,... hoac none" },
};

/* Chon thiet bi, neu chua co token thi ket noi luon */
static CDevice *choose_connected_device(void){
    CDevice *d = choose_device();
    if (d == NULL) return NULL;
    if (!d->token[0]) {
        printf("Thiet bi %s chua duoc xac thuc, tien hanh ket noi.\n", d->id);
        if (do_connect(d) < 0) return NULL;
    }
    return d;
}

/* ===================== Cac chuc nang dieu khien ===================== */

void menu_connect(void){
    CDevice *d = choose_device();
    if (d) do_connect(d);
}

void menu_change_password(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    char oldp[64], newp[64], again[64], msg[MAX_LINE];
    read_password("Mat khau cu: ", oldp, sizeof(oldp));
    read_password("Mat khau moi: ", newp, sizeof(newp));
    read_password("Nhap lai mat khau moi: ", again, sizeof(again));
    if (!valid_word(oldp) || !valid_word(newp)) {
        printf("Mat khau khong duoc rong hoac chua dau cach\n");
        return;
    }
    if (strcmp(newp, again) != 0) {
        printf("Mat khau nhap lai khong khop\n");
        return;
    }
    int code = device_call(d, msg, sizeof(msg), "CHPASS %s %s %s", d->token, oldp, newp);
    print_result(code, msg);
}

void menu_power(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    int c = read_int("1. Bat   2. Tat   : ", 0);
    if (c != 1 && c != 2) return;
    char msg[MAX_LINE];
    int code = device_call(d, msg, sizeof(msg), "POWER %s %s", d->token, c == 1 ? "ON" : "OFF");
    print_result(code, msg);
}

void menu_set_params(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    char msg[MAX_LINE];

    printf(" 1. Thiet lap thong so\n"
           " 2. Khoi tao lai thong so mac dinh\n"
           " 3. Xoa lich tuoi / chieu sang\n");
    int c = read_int("Lua chon: ", 0);
    if (c == 3) {
        if (strcmp(d->type, TYPE_PUMP) != 0 && strcmp(d->type, TYPE_LIGHT) != 0) {
            printf("Chi bom tuoi va den quang hop co lich de xoa.\n");
            return;
        }
        char confirm[8];
        read_line("Xoa toan bo lich cua thiet bi nay? (y/n): ", confirm, sizeof(confirm));
        if (strcmp(confirm, "y") != 0 && strcmp(confirm, "Y") != 0) {
            printf("Da huy xoa lich.\n");
            return;
        }
        int code = device_call(d, msg, sizeof(msg), "SET %s times=none", d->token);
        print_result(code, msg);
        if (code == RC_OK && strcmp(d->type, TYPE_PUMP) == 0)
            printf("Bom van tuoi tu dong khi do am duoi Hmin va van cho phep tuoi truc tiep.\n");
        return;
    }
    if (c == 2) {
        int code = device_call(d, msg, sizeof(msg), "RESET %s", d->token);
        print_result(code, msg);
        return;
    }
    if (c != 1) return;

    // Lay gia tri hien tai de nguoi dung biet
    int code = device_call(d, msg, sizeof(msg), "INFO %s", d->token);
    if (code != RC_OK) {
        print_result(code, msg);
        return;
    }
    KV kv[MAX_KV];
    int n = parse_kv(msg, kv, MAX_KV);

    printf("Nhap gia tri moi, bo trong de giu nguyen:\n");
    char cmd[MAX_LINE], val[128], prompt[256];
    int len = snprintf(cmd, sizeof(cmd), "SET %s", d->token), changed = 0;
    for (size_t i = 0; i < sizeof(PARAMS) / sizeof(PARAMS[0]); i++) {
        if (strcmp(PARAMS[i].type, d->type) != 0) continue;
        snprintf(prompt, sizeof(prompt), "  %s (%s) [%s]: ", label_of(d->type, PARAMS[i].key),
                 PARAMS[i].hint, kv_get(kv, n, PARAMS[i].key));
        if (read_line(prompt, val, sizeof(val)) <= 0) continue;
        if (strpbrk(val, " \t")) {
            printf("  Gia tri khong duoc chua dau cach, bo qua\n");
            continue;
        }
        len += snprintf(cmd + len, sizeof(cmd) - len, " %s=%s", PARAMS[i].key, val);
        changed++;
    }
    if (changed == 0) {
        printf("Khong co thay doi\n");
        return;
    }
    code = device_call(d, msg, sizeof(msg), "%s", cmd);
    print_result(code, msg);
}

void menu_direct_control(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    char arg[32] = "", msg[MAX_LINE];

    if (strcmp(d->type, TYPE_SENSOR) == 0) {
        printf("Yeu cau cam bien do ngay.\n");
    } else if (strcmp(d->type, TYPE_PUMP) == 0) {
        if (read_line("So lit nuoc can tuoi (Enter = luong mac dinh V): ", arg, sizeof(arg)) < 0) return;
    } else if (strcmp(d->type, TYPE_FERTILIZER) == 0) {
        if (read_line("So lit dung dich can bon (Enter = luong mac dinh V): ", arg, sizeof(arg)) < 0) return;
    } else if (strcmp(d->type, TYPE_LIGHT) == 0) {
        if (read_line("Bat den trong bao nhieu phut (0 = huy bat thu cong): ", arg, sizeof(arg)) <= 0) return;
    }
    if (strpbrk(arg, " \t")) {
        printf("Gia tri khong hop le\n");
        return;
    }
    int code = arg[0] ? device_call(d, msg, sizeof(msg), "RUN %s %s", d->token, arg)
                      : device_call(d, msg, sizeof(msg), "RUN %s", d->token);
    print_result(code, msg);
}

void menu_info(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    char msg[MAX_LINE];
    int code = device_call(d, msg, sizeof(msg), "INFO %s", d->token);
    if (code != RC_OK) {
        print_result(code, msg);
        return;
    }
    KV kv[MAX_KV];
    int n = parse_kv(msg, kv, MAX_KV);
    printf("\n--- Thong tin thiet bi %s (vuon %s) ---\n", d->id, d->garden);
    for (int i = 0; i < n; i++) printf("  %-34s %s\n", label_of(d->type, kv[i].key), kv[i].val);
}

void menu_log(void){
    CDevice *d = choose_connected_device();
    if (d == NULL) return;
    int lines = read_int("So dong log can xem [20]: ", 20);
    if (lines < 1) lines = 20;

    Link l;
    char msg[MAX_LINE], cmd[64], line[MAX_LINE];
    if (link_open(d, &l) < 0) return;
    snprintf(cmd, sizeof(cmd), "LOG %s %d", d->token, lines);
    int code = link_request(&l, msg, sizeof(msg), cmd);
    if (code == RC_LIST) {
        int k = atoi(msg);
        printf("\n--- %d dong log gan nhat cua %s ---\n", k, d->id);
        // Phan hoi nhieu dong: doc tiep dung k dong tu cung luong
        for (int i = 0; i < k; i++) {
            if (recv_line(l.fd, &l.sb, line, sizeof(line), REPLY_TIMEOUT_MS) != 1) {
                printf("(mat ket noi khi dang doc log)\n");
                break;
            }
            printf("  %s\n", line);
        }
    }
    link_close(&l);
    if (code == RC_UNAUTHORIZED) handle_unauthorized(d);
    else if (code != RC_LIST) print_result(code, msg);
}
