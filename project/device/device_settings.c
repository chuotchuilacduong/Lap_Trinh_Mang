#include "device_settings.h"
#include "atomic_file.h"

#include <ctype.h>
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
    d->plot = &g_plots[0];
    d->power = 1;
    d->listen_fd = -1;
    d->last_record_at = -1;
    d->last_auto = -AUTO_COOLDOWN;
    dev_set_default_params(d);
    d->next_record = d->interval;
}

int dev_valid_app_id(const char *id){
    if (id == NULL || !*id || strlen(id) >= sizeof(((Session *)0)->app_id)) return 0;
    for (const unsigned char *p = (const unsigned char *)id; *p; p++)
        if (isspace(*p) || iscntrl(*p)) return 0;
    return 1;
}

static int write_state(FILE *f, const void *data){
    const Device *d = data;
    char params[512];
    dev_format_params(d, params, sizeof(params));
    for (char *p = params; *p; p++)
        if (*p == ' ') *p = '\n';
    if (fprintf(f, "type=%s\npassword=%s\npower=%d\n%s\n",
                dev_type_name(d->type), d->password, d->power, params) < 0) return -1;
    for (int i = 0; i < MAX_SESSIONS; i++) {
        const Session *s = &d->sessions[i];
        if (s->token[0] && fprintf(f, "session=%s %s %ld\n", s->token, s->app_id, s->created) < 0)
            return -1;
    }
    return 0;
}

int dev_save_state(const Device *d){
    char path[128];
    state_path(d, path, sizeof(path));
    return atomic_write_file(path, write_state, d);
}

static int parse_session(const char *line, Session *session){
    char token[64], app[64], extra;
    long created;
    if (sscanf(line, "%63s %63s %ld %c", token, app, &created, &extra) != 3 ||
        strlen(token) != TOKEN_LEN || strspn(token, "0123456789abcdef") != TOKEN_LEN ||
        !dev_valid_app_id(app) || created < 0) return -1;
    memcpy(session->token, token, TOKEN_LEN + 1);
    memcpy(session->app_id, app, strlen(app) + 1);
    session->created = created;
    return 0;
}

int dev_load_state(Device *d){
    char path[128], line[512];
    state_path(d, path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (f == NULL) return -1;

    Device loaded = *d;
    memset(loaded.sessions, 0, sizeof(loaded.sessions));
    int sessions = 0, same_type = 1;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *eq = strchr(line, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        const char *key = line, *val = eq + 1;
        if (strcmp(key, "password") == 0) snprintf(loaded.password, sizeof(loaded.password), "%s", val);
        else if (strcmp(key, "power") == 0) loaded.power = atoi(val) ? 1 : 0;
        else if (strcmp(key, "type") == 0) same_type = strcmp(val, dev_type_name(loaded.type)) == 0;
        else if (strcmp(key, "session") == 0) {
            if (sessions < MAX_SESSIONS && parse_session(val, &loaded.sessions[sessions]) == 0) sessions++;
        } else dev_apply_param(&loaded, key, val);
    }
    int failed = ferror(f);
    if (fclose(f) < 0 || failed) return -1;
    if (!same_type) memset(loaded.sessions, 0, sizeof(loaded.sessions));
    if (dev_check_params(&loaded) < 0) dev_set_default_params(&loaded);
    loaded.next_record = g_sim_min + loaded.interval;
    *d = loaded;
    return 0;
}
