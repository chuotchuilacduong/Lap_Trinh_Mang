#include "device_settings.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void dev_fmt_hm(int minutes, char *buf){
    sprintf(buf, "%02d:%02d", (minutes / 60) % 24, minutes % 60);
}

static int parse_hm(const char *s, int *out){
    int h, m, used = 0;
    if (sscanf(s, "%d:%d%n", &h, &m, &used) != 2 || s[used] != '\0') return -1;
    if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
    *out = h * 60 + m;
    return 0;
}

/* ===================== Thong so ===================== */

void dev_set_default_params(Device *d){
    d->interval = 30;

    d->hmin = 30;
    d->hmax = 70;
    d->water_vol = 10;
    d->water_times[0] = 6 * 60;
    d->water_times[1] = 17 * 60;
    d->n_water_times = 2;

    d->nmin = 20;
    d->pmin = 15;
    d->kmin = 18;
    d->conc = 2;
    d->fert_vol = 5;

    d->watt = 100;
    d->light_on_at[0] = 18 * 60;
    d->light_off_at[0] = 22 * 60;
    d->n_light_slots = 1;
}

int dev_parse_num(const char *s, double *out, double lo, double hi){
    char *end;
    double x = strtod(s, &end);
    if (end == s || *end != '\0' || !isfinite(x) || x < lo || x > hi) return -1;
    *out = x;
    return 0;
}

/* "06:00,17:30" hoac "none" */
static int parse_times(const char *val, int *arr, int *n){
    if (strcasecmp(val, "none") == 0) {
        *n = 0;
        return 0;
    }
    char tmp[256], *save;
    snprintf(tmp, sizeof(tmp), "%s", val);
    int cnt = 0;
    for (char *p = strtok_r(tmp, ",", &save); p; p = strtok_r(NULL, ",", &save)) {
        if (cnt >= MAX_SLOTS || parse_hm(p, &arr[cnt]) < 0) return -1;
        cnt++;
    }
    if (cnt == 0) return -1;
    *n = cnt;
    return 0;
}

/* "18:00-22:00,04:00-06:00" hoac "none" */
static int parse_slots(const char *val, int *on, int *off, int *n){
    if (strcasecmp(val, "none") == 0) {
        *n = 0;
        return 0;
    }
    char tmp[256], *save;
    snprintf(tmp, sizeof(tmp), "%s", val);
    int cnt = 0;
    for (char *p = strtok_r(tmp, ",", &save); p; p = strtok_r(NULL, ",", &save)) {
        char *dash = strchr(p, '-');
        if (cnt >= MAX_SLOTS || dash == NULL) return -1;
        *dash = '\0';
        if (parse_hm(p, &on[cnt]) < 0 || parse_hm(dash + 1, &off[cnt]) < 0 || on[cnt] == off[cnt]) return -1;
        cnt++;
    }
    if (cnt == 0) return -1;
    *n = cnt;
    return 0;
}

static void format_times(const int *arr, int n, char *buf){
    if (n == 0) {
        strcpy(buf, "none");
        return;
    }
    buf[0] = '\0';
    for (int i = 0; i < n; i++) {
        char hm[8];
        dev_fmt_hm(arr[i], hm);
        if (i > 0) strcat(buf, ",");
        strcat(buf, hm);
    }
}

static void format_slots(const int *on, const int *off, int n, char *buf){
    if (n == 0) {
        strcpy(buf, "none");
        return;
    }
    buf[0] = '\0';
    for (int i = 0; i < n; i++) {
        char a[8], b[8];
        dev_fmt_hm(on[i], a);
        dev_fmt_hm(off[i], b);
        if (i > 0) strcat(buf, ",");
        strcat(buf, a);
        strcat(buf, "-");
        strcat(buf, b);
    }
}

/* Gan 1 thong so theo loai thiet bi. Tra ve 0 neu hop le */
int dev_apply_param(Device *d, const char *key, const char *val){
    double x;
    switch (d->type) {
    case DEV_SENSOR:
        if (strcmp(key, "interval") == 0) {
            if (dev_parse_num(val, &x, 1, 1440) < 0) return -1;
            d->interval = (int)x;
            d->next_record = g_sim_min + d->interval;
            return 0;
        }
        break;
    case DEV_PUMP:
        if (strcmp(key, "hmin") == 0) return dev_parse_num(val, &d->hmin, 0, 100);
        if (strcmp(key, "hmax") == 0) return dev_parse_num(val, &d->hmax, 0, 100);
        if (strcmp(key, "vol") == 0) return dev_parse_num(val, &d->water_vol, 0.1, 1000);
        if (strcmp(key, "times") == 0) return parse_times(val, d->water_times, &d->n_water_times);
        break;
    case DEV_FERTILIZER:
        if (strcmp(key, "nmin") == 0) return dev_parse_num(val, &d->nmin, 0, 1000);
        if (strcmp(key, "pmin") == 0) return dev_parse_num(val, &d->pmin, 0, 1000);
        if (strcmp(key, "kmin") == 0) return dev_parse_num(val, &d->kmin, 0, 1000);
        if (strcmp(key, "conc") == 0) return dev_parse_num(val, &d->conc, 0.1, 100);
        if (strcmp(key, "vol") == 0) return dev_parse_num(val, &d->fert_vol, 0.1, 1000);
        break;
    case DEV_LIGHT:
        if (strcmp(key, "watt") == 0) return dev_parse_num(val, &d->watt, 1, 10000);
        if (strcmp(key, "times") == 0) return parse_slots(val, d->light_on_at, d->light_off_at, &d->n_light_slots);
        break;
    default:
        break;
    }
    return -1;
}

int dev_check_params(const Device *d){
    if (d->type == DEV_PUMP && d->hmin >= d->hmax) return -1;
    return 0;
}

/* Dinh dang thong so dang "key=value key=value" (cung cu phap voi lenh SET) */
void dev_format_params(const Device *d, char *buf, size_t sz){
    char t[256];
    switch (d->type) {
    case DEV_SENSOR:
        snprintf(buf, sz, "interval=%d", d->interval);
        break;
    case DEV_PUMP:
        format_times(d->water_times, d->n_water_times, t);
        snprintf(buf, sz, "hmin=%g hmax=%g vol=%g times=%s", d->hmin, d->hmax, d->water_vol, t);
        break;
    case DEV_FERTILIZER:
        snprintf(buf, sz, "nmin=%g pmin=%g kmin=%g conc=%g vol=%g",
                 d->nmin, d->pmin, d->kmin, d->conc, d->fert_vol);
        break;
    case DEV_LIGHT:
        format_slots(d->light_on_at, d->light_off_at, d->n_light_slots, t);
        snprintf(buf, sz, "watt=%g times=%s", d->watt, t);
        break;
    default:
        buf[0] = '\0';
    }
}

static void state_path(const Device *d, char *buf, size_t sz){
    snprintf(buf, sz, "state/%s.state", d->id);
}

void dev_init(Device *d, DevType type, const char *id, const char *password, int port){
    memset(d, 0, sizeof(*d));
    d->type = type;
    snprintf(d->id, sizeof(d->id), "%s", id);
    snprintf(d->password, sizeof(d->password), "%s", password);
    d->port = port;
    d->power = 1;
    d->listen_fd = -1;
    d->last_record_at = -1;
    d->last_auto = -AUTO_COOLDOWN;
    dev_set_default_params(d);
    d->next_record = d->interval;
}

void dev_save_state(Device *d){
    char path[128], params[512];
    state_path(d, path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (f == NULL) return;
    dev_format_params(d, params, sizeof(params));
    for (char *p = params; *p; p++)
        if (*p == ' ') *p = '\n';
    fprintf(f, "type=%s\npassword=%s\npower=%d\n%s\n",
            dev_type_name(d->type), d->password, d->power, params);
    fclose(f);
}

int dev_load_state(Device *d){
    char path[128], line[512];
    state_path(d, path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (f == NULL) return -1;

    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *eq = strchr(line, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        const char *key = line, *val = eq + 1;
        if (strcmp(key, "password") == 0) snprintf(d->password, sizeof(d->password), "%s", val);
        else if (strcmp(key, "power") == 0) d->power = atoi(val) ? 1 : 0;
        else if (strcmp(key, "type") != 0) dev_apply_param(d, key, val);
    }
    fclose(f);
    if (dev_check_params(d) < 0) dev_set_default_params(d);
    d->next_record = g_sim_min + d->interval;
    return 0;
}
