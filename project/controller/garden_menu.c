#include "controller_ui.h"
#include "protocol.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_garden_list(void){
    printf("%-4s %-16s %-10s %s\n", "STT", "Ten vuon", "Thiet bi", "Vi tri");
    for (int i = 0; i < g_ngardens; i++)
        printf("%-4d %-16s %-10d %s\n", i + 1, g_gardens[i].name,
               store_count_devices(g_gardens[i].name), g_gardens[i].location);
}

static Garden *create_garden(void){
    char name[32], loc[64];
    read_line("Ten vuon (khong dau cach): ", name, sizeof(name));
    if (!valid_word(name)) {
        printf("Ten vuon khong hop le\n");
        return NULL;
    }
    if (read_line("Vi tri / mo ta: ", loc, sizeof(loc)) < 0) return NULL;
    if (strchr(loc, '|')) {
        printf("Mo ta khong duoc chua ky tu '|'\n");
        return NULL;
    }
    Garden *g = store_add_garden(name, loc);
    if (g == NULL) printf("Vuon da ton tai hoac danh sach day\n");
    else {
        save_store_checked();
        printf("Da tao vuon %s\n", name);
    }
    return g;
}

Garden *choose_garden(int allow_create){
    if (g_ngardens > 0) print_garden_list();
    else printf("Chua co vuon nao.\n");
    int k = read_int(allow_create ? "Chon vuon (0 = tao vuon moi): " : "Chon vuon (0 = huy): ", 0);
    if (k == 0 && allow_create) return create_garden();
    if (k < 1 || k > g_ngardens) return NULL;
    return &g_gardens[k - 1];
}

/* ===================== Quan ly vuon ===================== */

static void show_garden(Garden *g){
    char msg[MAX_LINE];
    printf("\n=== Vuon %s (%s) ===\n", g->name, g->location);
    if (store_count_devices(g->name) == 0) {
        printf("Vuon chua co thiet bi.\n");
        return;
    }
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, g->name) != 0) continue;
        printf("  - %-12s %-11s ", d->id, d->type);
        if (!d->token[0]) {
            printf("chua ket noi\n");
            continue;
        }
        fflush(stdout);
        int code = device_call(d, msg, sizeof(msg), "INFO %s", d->token);
        if (code != RC_OK) {
            if (code != RC_UNAUTHORIZED) printf("khong lay duoc thong tin\n");
            continue;
        }
        KV kv[MAX_KV];
        int n = parse_kv(msg, kv, MAX_KV);
        printf("nguon %-3s ", kv_get(kv, n, "power"));
        if (strcmp(d->type, TYPE_SENSOR) == 0)
            printf("do am %s%%, N/P/K %s/%s/%s (ghi luc %s)\n", kv_get(kv, n, "humidity"), kv_get(kv, n, "n"),
                   kv_get(kv, n, "p"), kv_get(kv, n, "k"), kv_get(kv, n, "last_record"));
        else if (strcmp(d->type, TYPE_PUMP) == 0)
            printf("do am %s%%, Hmin/Hmax %s/%s, da tuoi %s lit\n", kv_get(kv, n, "humidity"),
                   kv_get(kv, n, "hmin"), kv_get(kv, n, "hmax"), kv_get(kv, n, "total_water"));
        else if (strcmp(d->type, TYPE_FERTILIZER) == 0)
            printf("N/P/K %s/%s/%s, da bon %s g\n", kv_get(kv, n, "n"), kv_get(kv, n, "p"),
                   kv_get(kv, n, "k"), kv_get(kv, n, "total_fert"));
        else if (strcmp(d->type, TYPE_LIGHT) == 0)
            printf("den %s, %s W, lich %s\n", kv_get(kv, n, "light"), kv_get(kv, n, "watt"), kv_get(kv, n, "times"));
        else
            printf("\n");
    }
}

/* Chi cong cac chi so huu han, khong am tu INFO cua dung thiet bi. */
static int add_resource(const KV *kv, int n, const char *key, double *total){
    const char *value = kv_get(kv, n, key);
    char *end;
    errno = 0;
    double amount = strtod(value, &end);
    if (end == value || *end != '\0' || errno == ERANGE || !isfinite(amount) ||
        amount < 0 || !isfinite(*total + amount)) return -1;
    *total += amount;
    return 0;
}

static void show_garden_resources(Garden *g){
    struct {
        const char *type, *key, *label, *unit;
        double total;
        int expected, received;
    } resources[] = {
        { TYPE_PUMP, "total_water", "Nuoc tu cac bom tuoi", "lit", 0, 0, 0 },
        { TYPE_FERTILIZER, "total_fert", "Phan bon NPK", "g", 0, 0, 0 },
        { TYPE_LIGHT, "energy_wh", "Dien den quang hop", "Wh", 0, 0, 0 },
    };
    int count = store_count_devices(g->name), read = 0;
    printf("\n=== THONG KE TAI NGUYEN VUON %s (%s) ===\n", g->name, g->location);
    if (count == 0) {
        printf("Vuon chua co thiet bi.\n");
        return;
    }
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, g->name) != 0) continue;
        int resource = -1;
        for (size_t j = 0; j < sizeof(resources) / sizeof(resources[0]); j++) {
            if (strcmp(d->type, resources[j].type) == 0) {
                resource = (int)j;
                resources[j].expected++;
                break;
            }
        }
        if (!d->token[0]) {
            printf("  %s: chua xac thuc, hay ket noi thiet bi.\n", d->id);
            continue;
        }
        char msg[MAX_LINE];
        int code = device_call(d, msg, sizeof(msg), "INFO %s", d->token);
        if (code != RC_OK) {
            printf("  %s: khong lay duoc du lieu (%d).\n", d->id, code);
            continue;
        }
        KV kv[MAX_KV];
        int n = parse_kv(msg, kv, MAX_KV);
        if (strcmp(kv_get(kv, n, "id"), d->id) != 0 ||
            strcmp(kv_get(kv, n, "type"), d->type) != 0) {
            printf("  %s: phan hoi khong khop ID/loai thiet bi, bo qua.\n", d->id);
            continue;
        }
        read++;
        if (resource >= 0) {
            if (add_resource(kv, n, resources[resource].key, &resources[resource].total) == 0)
                resources[resource].received++;
            else
                printf("  %s: thieu hoac sai chi so %s, bo qua chi so.\n", d->id, resources[resource].key);
        }
    }
    printf("Doc duoc thong tin: %d/%d thiet bi.\n", read, count);
    for (size_t i = 0; i < sizeof(resources) / sizeof(resources[0]); i++) {
        printf("  %s: ", resources[i].label);
        if (resources[i].expected == 0) printf("khong co thiet bi.\n");
        else if (resources[i].received == 0)
            printf("chua co du lieu (0/%d thiet bi).\n", resources[i].expected);
        else
            printf("%.1f %s (%d/%d thiet bi)%s\n", resources[i].total, resources[i].unit,
                   resources[i].received, resources[i].expected,
                   resources[i].received < resources[i].expected ? " - CHUA DAY DU" : "");
    }
    printf("Chi cong chi so doc duoc; moi thiet bi tinh tu dau phien mo phong, khong phai theo ngay.\n"
           "Nuoc chi gom cac bom tuoi, khong gom nuoc hoa phan.\n");
}

static void power_garden(Garden *g){
    int count = store_count_devices(g->name);
    if (count == 0) {
        printf("Vuon chua co thiet bi.\n");
        return;
    }
    printf("\n=== BAT / TAT THIET BI VUON %s ===\n", g->name);
    print_device_table(g->name);
    int action = read_int("1. Bat tat ca   2. Tat tat ca   0. Huy: ", 0);
    if (action == 0) return;
    if (action != 1 && action != 2) {
        printf("Lua chon khong hop le.\n");
        return;
    }
    const char *power = action == 1 ? "ON" : "OFF";
    char confirm[MAX_LINE];
    printf("Yeu cau %s cho %d thiet bi trong vuon %s.\n", power, count, g->name);
    if (action == 1)
        printf("Khi bat, cac co che tu dong va lich da luu se hoat dong tro lai.\n");
    read_line("Xac nhan thuc hien? (y/n): ", confirm, sizeof(confirm));
    if (strcmp(confirm, "y") != 0 && strcmp(confirm, "Y") != 0) {
        printf("Da huy bat/tat vuon, khong gui lenh.\n");
        return;
    }

    int success = 0, failed = 0, skipped = 0;
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, g->name) != 0) continue;
        if (!d->token[0]) {
            printf("  %s: bo qua, chua xac thuc.\n", d->id);
            skipped++;
            continue;
        }
        char msg[MAX_LINE];
        /* Kiem tra danh tinh truoc khi dieu khien neu IP/cong da doi chu. */
        int code = device_call(d, msg, sizeof(msg), "INFO %s", d->token);
        if (code == RC_OK) {
            KV kv[MAX_KV];
            int n = parse_kv(msg, kv, MAX_KV);
            if (strcmp(kv_get(kv, n, "id"), d->id) != 0 ||
                strcmp(kv_get(kv, n, "type"), d->type) != 0) {
                printf("  %s: that bai, phan hoi khong khop ID/loai thiet bi.\n", d->id);
                failed++;
                continue;
            }
            code = device_call(d, msg, sizeof(msg), "POWER %s %s", d->token, power);
        }
        if (code == RC_OK) {
            printf("  %s: thanh cong %s.\n", d->id, power);
            success++;
        } else {
            printf("  %s: that bai (%d): %s\n", d->id, code, msg);
            failed++;
        }
    }
    printf("Ket qua vuon %s: %d thanh cong, %d that bai, %d bo qua / %d thiet bi.\n",
           g->name, success, failed, skipped, count);
    printf("Cac lenh duoc xu ly lan luot; thiet bi thanh cong giu trang thai moi.\n");
}

static void edit_garden(void){
    Garden *g = choose_garden(0);
    if (g == NULL) return;
    char name[MAX_LINE], location[MAX_LINE];
    printf("Vuon %s, vi tri: %s\nNhap gia tri moi, bo trong de giu nguyen.\n", g->name, g->location);
    if (read_line("Ten vuon moi (toi da 31 byte, khong dau cach): ", name, sizeof(name)) < 0 ||
        read_line("Vi tri / mo ta moi (toi da 63 byte): ", location, sizeof(location)) < 0) return;
    if (store_update_garden(g->name, name[0] ? name : g->name,
                            location[0] ? location : g->location) < 0) {
        printf("Khong the sua: ten trung, qua dai hoac chua ky tu khong hop le (dau cach trong ten, |, CR/LF).\n");
        return;
    }
    if (save_store_checked() < 0) {
        printf("Da sua trong bo nho nhung khong luu duoc ra file. Hay kiem tra thu muc du lieu.\n");
        return;
    }
    printf("Da cap nhat vuon %s (%s), giu nguyen %d thiet bi.\n",
           g->name, g->location, store_count_devices(g->name));
}

void menu_gardens(void){
    while (1) {
        printf("\n--- QUAN LY VUON CAY ---\n"
               " 1. Danh sach vuon\n"
               " 2. Tao vuon moi\n"
               " 3. Xem chi tiet vuon\n"
               " 4. Chuyen thiet bi sang vuon khac\n"
               " 5. Xoa thiet bi khoi vuon\n"
               " 6. Xoa vuon\n"
               " 7. Sua ten / vi tri vuon\n"
               " 8. Thong ke tai nguyen vuon\n"
               " 9. Bat / tat toan bo thiet bi trong vuon\n"
               " 0. Quay lai\n");
        int c = read_int("Lua chon: ", -1);
        Garden *g;
        CDevice *d;
        char buf[8];
        switch (c) {
        case 0:
            return;
        case 1:
            if (g_ngardens == 0) printf("Chua co vuon nao.\n");
            else print_garden_list();
            break;
        case 2:
            create_garden();
            break;
        case 3:
            if ((g = choose_garden(0)) != NULL) show_garden(g);
            break;
        case 4:
            if ((d = choose_device()) == NULL) break;
            if ((g = choose_garden(1)) == NULL) break;
            snprintf(d->garden, sizeof(d->garden), "%s", g->name);
            save_store_checked();
            printf("Da chuyen %s sang vuon %s\n", d->id, g->name);
            break;
        case 5:
            if ((d = choose_device()) == NULL) break;
            printf("Da xoa thiet bi %s khoi vuon %s\n", d->id, d->garden);
            store_remove_device(d);
            save_store_checked();
            break;
        case 6:
            if ((g = choose_garden(0)) == NULL) break;
            printf("Xoa vuon %s cung %d thiet bi?", g->name, store_count_devices(g->name));
            read_line(" (y/n): ", buf, sizeof(buf));
            if (buf[0] == 'y' || buf[0] == 'Y') {
                char name[32];
                snprintf(name, sizeof(name), "%s", g->name);
                store_remove_garden(name);
                save_store_checked();
                printf("Da xoa vuon %s\n", name);
            }
            break;
        case 7:
            edit_garden();
            break;
        case 8:
            if ((g = choose_garden(0)) != NULL) show_garden_resources(g);
            break;
        case 9:
            if ((g = choose_garden(0)) != NULL) power_garden(g);
            break;
        default:
            printf("Lua chon khong hop le\n");
        }
    }
}
