#include "device_settings.h"
#include "net.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <fcntl.h>
#include <unistd.h>

#define WATER_EFFECT 1.5     // moi lit nuoc lam tang do am 1.5%
#define FERT_EFFECT 0.5      // moi gam phan lam tang N, P, K 0.5 mg/kg
#define LOG_LINE 256
#define MAX_LOG_LINES 200

#define ENV_DEFAULT { 55.0, 35.0, 30.0, 32.0 }

Plot g_plots[MAX_PLOTS] = { { "", ENV_DEFAULT } };
int g_nplots = 1;
long g_sim_min = 0;
int g_start_tod = 0;

static const char *TYPE_NAMES[DEV_TYPE_COUNT] = { TYPE_SENSOR, TYPE_PUMP, TYPE_FERTILIZER, TYPE_LIGHT };

const char *dev_type_name(DevType t){
    return TYPE_NAMES[t];
}

int dev_type_parse(const char *s){
    for (int i = 0; i < DEV_TYPE_COUNT; i++)
        if (strcasecmp(s, TYPE_NAMES[i]) == 0) return i;
    if (strcasecmp(s, "FERT") == 0) return DEV_FERTILIZER;
    return -1;
}

/* ===================== Thoi gian mo phong ===================== */

static int sim_tod(void){
    return (int)((g_start_tod + g_sim_min) % 1440);
}

static int sim_day(void){
    return (int)((g_start_tod + g_sim_min) / 1440) + 1;
}

/* ===================== Khoi tao, luu trang thai, log ===================== */

static void log_path(const Device *d, char *buf, size_t sz){
    snprintf(buf, sz, "logs/%s.log", d->id);
}

void dev_open_log(Device *d){
    char path[128];
    log_path(d, path, sizeof(path));
    d->logf = fopen(path, "a");
}

void dev_log(Device *d, const char *fmt, ...){
    char msg[512], hm[8];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    dev_fmt_hm(sim_tod(), hm);
    if (d->logf) {
        fprintf(d->logf, "[Ngay %d %s] %s\n", sim_day(), hm, msg);
        fflush(d->logf);
    }
    printf("[Ngay %d %s] %-10s %s\n", sim_day(), hm, d->id, msg);
    fflush(stdout);
}

/* ===================== Mo phong ===================== */

static double noise(double amp){
    return ((double)rand() / RAND_MAX * 2 - 1) * amp;
}

static double clamp(double x, double lo, double hi){
    return x < lo ? lo : (x > hi ? hi : x);
}

void plot_init(Plot *p, const char *name){
    snprintf(p->name, sizeof(p->name), "%s", name);
    p->env = (Environment)ENV_DEFAULT;
}

/* Moi phut mo phong: dat mat nuoc va cay hap thu dinh duong */
void env_tick(Environment *env){
    env->humidity = clamp(env->humidity - 0.08 + noise(0.03), 0, 100);
    env->n = clamp(env->n - 0.03 + noise(0.01), 0, 1000);
    env->p = clamp(env->p - 0.02 + noise(0.01), 0, 1000);
    env->k = clamp(env->k - 0.025 + noise(0.01), 0, 1000);
}

static void take_reading(Device *d){
    Environment *env = &d->plot->env;
    d->last_reading = *env;
    d->last_record_at = g_sim_min;
    dev_log(d, "Ghi nhan: do am=%.1f%% N=%.1f P=%.1f K=%.1f (mg/kg)",
            env->humidity, env->n, env->p, env->k);
}

static void do_water(Device *d, double liters, const char *reason){
    Environment *env = &d->plot->env;
    double before = env->humidity;
    env->humidity = clamp(env->humidity + liters * WATER_EFFECT, 0, 100);
    d->total_water += liters;
    dev_log(d, "Tuoi %.1f lit nuoc (%s). Do am %.1f%% -> %.1f%%", liters, reason, before, env->humidity);
}

static void do_fertilize(Device *d, double liters, const char *reason){
    Environment *env = &d->plot->env;
    double grams = d->conc * liters;
    env->n += grams * FERT_EFFECT;
    env->p += grams * FERT_EFFECT;
    env->k += grams * FERT_EFFECT;
    env->humidity = clamp(env->humidity + liters * WATER_EFFECT, 0, 100);
    d->total_fert += grams;
    dev_log(d, "Bon %.1f g phan NPK hoa vao %.1f lit nuoc (%s). N=%.1f P=%.1f K=%.1f",
            grams, liters, reason, env->n, env->p, env->k);
}

static int in_light_slot(const Device *d, int tod){
    for (int i = 0; i < d->n_light_slots; i++) {
        int on = d->light_on_at[i], off = d->light_off_at[i];
        if (on < off ? (tod >= on && tod < off) : (tod >= on || tod < off)) return 1;
    }
    return 0;
}

static void update_light(Device *d){
    int manual = g_sim_min < d->manual_until;
    int want = d->power && (manual || in_light_slot(d, sim_tod()));
    if (want != d->light_state) {
        d->light_state = want;
        if (want) dev_log(d, "Bat den %.0f W (%s)", d->watt, manual ? "thu cong" : "theo lich");
        else dev_log(d, "Tat den");
    }
}

/* Goi moi phut mo phong cho tung thiet bi */
void dev_tick(Device *d){
    Environment *env = &d->plot->env;
    int tod = sim_tod();
    char reason[128], hm[8];

    if (d->type == DEV_LIGHT) {
        update_light(d);
        if (d->light_state) d->energy_wh += d->watt / 60.0;
        return;
    }
    if (!d->power) return;

    switch (d->type) {
    case DEV_SENSOR:
        if (g_sim_min >= d->next_record) {
            take_reading(d);
            d->next_record = g_sim_min + d->interval;
        }
        break;
    case DEV_PUMP:
        // Co che 1: tuoi theo lich neu do am khong vuot Hmax
        for (int i = 0; i < d->n_water_times; i++) {
            if (d->water_times[i] != tod) continue;
            dev_fmt_hm(tod, hm);
            if (env->humidity <= d->hmax) {
                snprintf(reason, sizeof(reason), "lich tuoi %s", hm);
                do_water(d, d->water_vol, reason);
            } else {
                dev_log(d, "Bo qua lich tuoi %s: do am %.1f%% vuot Hmax %g%%", hm, env->humidity, d->hmax);
            }
        }
        // Co che 2: tuoi khi do am duoi Hmin
        if (env->humidity < d->hmin && g_sim_min - d->last_auto >= AUTO_COOLDOWN) {
            snprintf(reason, sizeof(reason), "do am %.1f%% < Hmin %g%%", env->humidity, d->hmin);
            do_water(d, d->water_vol, reason);
            d->last_auto = g_sim_min;
        }
        break;
    case DEV_FERTILIZER:
        if ((env->n < d->nmin || env->p < d->pmin || env->k < d->kmin) &&
            g_sim_min - d->last_auto >= AUTO_COOLDOWN) {
            snprintf(reason, sizeof(reason), "dinh duong duoi nguong: N=%.1f/%g P=%.1f/%g K=%.1f/%g",
                     env->n, d->nmin, env->p, d->pmin, env->k, d->kmin);
            do_fertilize(d, d->fert_vol, reason);
            d->last_auto = g_sim_min;
        }
        break;
    default:
        break;
    }
}

/* ===================== Phien lam viec (token) ===================== */

static void random_token(char *out){
    unsigned char raw[TOKEN_LEN / 2];
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0 || read(fd, raw, sizeof(raw)) != (ssize_t)sizeof(raw)) {
        for (size_t i = 0; i < sizeof(raw); i++) raw[i] = rand() & 0xFF;
    }
    if (fd >= 0) close(fd);
    for (size_t i = 0; i < sizeof(raw); i++) sprintf(out + 2 * i, "%02x", raw[i]);
}

static Session *find_session(Device *d, const char *token){
    if (token == NULL) return NULL;
    for (int i = 0; i < MAX_SESSIONS; i++)
        if (d->sessions[i].token[0] && strcmp(d->sessions[i].token, token) == 0) return &d->sessions[i];
    return NULL;
}

static Session *new_session(Device *d, const char *app_id){
    Session *slot = NULL;
    // Moi app chi giu 1 token: ket noi lai thi cap token moi
    for (int i = 0; i < MAX_SESSIONS && !slot; i++)
        if (d->sessions[i].token[0] && strcmp(d->sessions[i].app_id, app_id) == 0) slot = &d->sessions[i];
    for (int i = 0; i < MAX_SESSIONS && !slot; i++)
        if (!d->sessions[i].token[0]) slot = &d->sessions[i];
    if (!slot) {
        slot = &d->sessions[0];
        for (int i = 1; i < MAX_SESSIONS; i++)
            if (d->sessions[i].created < slot->created) slot = &d->sessions[i];
    }
    random_token(slot->token);
    snprintf(slot->app_id, sizeof(slot->app_id), "%s", app_id);
    slot->created = g_sim_min;
    return slot;
}

/* ===================== Xu ly lenh ===================== */

static void send_info(Device *d, int fd){
    Environment *env = &d->plot->env;
    char buf[1024], params[512], hm[8];
    dev_fmt_hm(sim_tod(), hm);
    dev_format_params(d, params, sizeof(params));
    int len = snprintf(buf, sizeof(buf), "id=%s type=%s power=%s day=%d time=%s %s",
                       d->id, dev_type_name(d->type), d->power ? "ON" : "OFF", sim_day(), hm, params);

    switch (d->type) {
    case DEV_SENSOR:
        if (d->last_record_at < 0) {
            snprintf(buf + len, sizeof(buf) - len, " last_record=none");
        } else {
            long t = g_start_tod + d->last_record_at;
            dev_fmt_hm((int)(t % 1440), hm);
            snprintf(buf + len, sizeof(buf) - len, " last_record=Ngay%ld-%s humidity=%.1f n=%.1f p=%.1f k=%.1f",
                     t / 1440 + 1, hm, d->last_reading.humidity, d->last_reading.n,
                     d->last_reading.p, d->last_reading.k);
        }
        break;
    case DEV_PUMP:
        snprintf(buf + len, sizeof(buf) - len, " humidity=%.1f total_water=%.1f", env->humidity, d->total_water);
        break;
    case DEV_FERTILIZER:
        snprintf(buf + len, sizeof(buf) - len, " n=%.1f p=%.1f k=%.1f total_fert=%.1f",
                 env->n, env->p, env->k, d->total_fert);
        break;
    case DEV_LIGHT:
        snprintf(buf + len, sizeof(buf) - len, " light=%s manual_min=%ld energy_wh=%.1f",
                 d->light_state ? "ON" : "OFF",
                 d->manual_until > g_sim_min ? d->manual_until - g_sim_min : 0, d->energy_wh);
        break;
    default:
        break;
    }
    send_linef(fd, "%d %s", RC_OK, buf);
}

static void send_log(Device *d, int fd, int n){
    static char ring[MAX_LOG_LINES][LOG_LINE];
    char path[128], line[LOG_LINE];
    log_path(d, path, sizeof(path));

    int count = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        // Chi doc phan duoi file (du chua n dong) thay vi ca file log co the rat lon
        long window = (long)(n + 1) * LOG_LINE;
        if (fseek(f, -window, SEEK_END) == 0) {
            char *partial = fgets(line, sizeof(line), f);   // bo dong dau co the bi cat do
            (void)partial;
        } else {
            rewind(f);
        }
        while (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = '\0';
            if (line[0] == '\0') continue;
            strcpy(ring[count % n], line);
            count++;
        }
        fclose(f);
    }
    int k = count < n ? count : n;
    send_linef(fd, "%d %d", RC_LIST, k);
    for (int i = count - k; i < count; i++) send_linef(fd, "%s", ring[i % n]);
}

static int commit_device_state(Device *d, const Device *pending, int fd){
    if (dev_save_state(pending) < 0) {
        send_linef(fd, "%d Khong luu duoc trang thai thiet bi", RC_SERVER_ERROR);
        return -1;
    }
    *d = *pending;
    return 0;
}

static void cmd_set(Device *d, int fd, char **save, const Session *s){
    Device tmp = *d;
    char applied[512] = "";
    int count = 0;
    // Kiem tra het tren ban sao truoc, chi ap dung khi tat ca hop le
    for (char *kv = strtok_r(NULL, " \t", save); kv; kv = strtok_r(NULL, " \t", save)) {
        char *eq = strchr(kv, '=');
        if (eq == NULL) {
            send_linef(fd, "%d Tham so khong hop le: %s", RC_BAD_REQUEST, kv);
            return;
        }
        *eq = '\0';
        if (dev_apply_param(&tmp, kv, eq + 1) < 0) {
            send_linef(fd, "%d Tham so khong hop le: %s=%s", RC_BAD_REQUEST, kv, eq + 1);
            return;
        }
        *eq = '=';
        if (strlen(applied) + strlen(kv) + 2 < sizeof(applied)) {
            if (count > 0) strcat(applied, " ");
            strcat(applied, kv);
        }
        count++;
    }
    if (count == 0) {
        send_linef(fd, "%d Cu phap: SET <token> key=value ...", RC_BAD_REQUEST);
        return;
    }
    if (dev_check_params(&tmp) < 0) {
        send_linef(fd, "%d Hmin phai nho hon Hmax", RC_BAD_REQUEST);
        return;
    }
    if (commit_device_state(d, &tmp, fd) < 0) return;
    dev_log(d, "App %s cap nhat thong so: %s", s->app_id, applied);
    if (d->type == DEV_LIGHT) update_light(d);
    send_linef(fd, "%d Da cap nhat %d thong so", RC_OK, count);
}

static void cmd_run(Device *d, int fd, const char *arg, const Session *s){
    Environment *env = &d->plot->env;
    char reason[128];
    double x;
    if (!d->power) {
        send_linef(fd, "%d Thiet bi dang tat", RC_DEVICE_OFF);
        return;
    }
    snprintf(reason, sizeof(reason), "dieu khien truc tiep boi app %s", s->app_id);

    switch (d->type) {
    case DEV_SENSOR:
        take_reading(d);
        send_linef(fd, "%d Do am=%.1f%% N=%.1f P=%.1f K=%.1f", RC_OK,
                   d->last_reading.humidity, d->last_reading.n, d->last_reading.p, d->last_reading.k);
        break;
    case DEV_PUMP:
        x = d->water_vol;
        if (arg && dev_parse_num(arg, &x, 0.1, 1000) < 0) {
            send_linef(fd, "%d So lit khong hop le (0.1 - 1000)", RC_BAD_REQUEST);
            return;
        }
        do_water(d, x, reason);
        send_linef(fd, "%d Da tuoi %.1f lit. Do am hien tai %.1f%%", RC_OK, x, env->humidity);
        break;
    case DEV_FERTILIZER:
        x = d->fert_vol;
        if (arg && dev_parse_num(arg, &x, 0.1, 1000) < 0) {
            send_linef(fd, "%d So lit khong hop le (0.1 - 1000)", RC_BAD_REQUEST);
            return;
        }
        do_fertilize(d, x, reason);
        send_linef(fd, "%d Da bon %.1f g phan. N=%.1f P=%.1f K=%.1f", RC_OK,
                   d->conc * x, env->n, env->p, env->k);
        break;
    case DEV_LIGHT:
        if (arg == NULL || dev_parse_num(arg, &x, 0, 1440) < 0) {
            send_linef(fd, "%d Cu phap: RUN <token> <so phut> (0 = huy bat thu cong)", RC_BAD_REQUEST);
            return;
        }
        d->manual_until = g_sim_min + (long)x;
        dev_log(d, "App %s bat den thu cong %ld phut", s->app_id, (long)x);
        update_light(d);
        send_linef(fd, "%d Den dang %s", RC_OK, d->light_state ? "BAT" : "TAT");
        break;
    default:
        break;
    }
}

int dev_handle_command(Device *d, int fd, char *line, const char *peer){
    char *save;
    char *cmd = strtok_r(line, " \t", &save);
    if (cmd == NULL) return 0;

    if (strcasecmp(cmd, "QUIT") == 0) {
        send_linef(fd, "%d Tam biet", RC_OK);
        return 1;
    }

    if (strcasecmp(cmd, "CONNECT") == 0) {
        char *app = strtok_r(NULL, " \t", &save);
        char *pass = strtok_r(NULL, " \t", &save);
        if (!dev_valid_app_id(app) || pass == NULL) {
            send_linef(fd, "%d Cu phap: CONNECT <app_id> <password>", RC_BAD_REQUEST);
        } else if (strcmp(pass, d->password) != 0) {
            dev_log(d, "App %s (%s) ket noi that bai: sai mat khau", app, peer);
            send_linef(fd, "%d Sai mat khau", RC_WRONG_PASSWORD);
        } else {
            Device pending = *d;
            Session *s = new_session(&pending, app);
            if (commit_device_state(d, &pending, fd) < 0) return 0;
            dev_log(d, "App %s (%s) ket noi thanh cong", app, peer);
            send_linef(fd, "%d %s %s %s", RC_OK, s->token, d->id, dev_type_name(d->type));
        }
        return 0;
    }

    static const char *AUTH_CMDS[] = { "CHPASS", "POWER", "INFO", "SET", "RESET", "RUN", "LOG" };
    int known = 0;
    for (size_t i = 0; i < sizeof(AUTH_CMDS) / sizeof(AUTH_CMDS[0]); i++)
        if (strcasecmp(cmd, AUTH_CMDS[i]) == 0) known = 1;
    if (!known) {
        send_linef(fd, "%d Lenh khong ho tro: %s", RC_UNKNOWN_CMD, cmd);
        return 0;
    }

    // Cac lenh con lai deu phai kem token hop le
    Session *s = find_session(d, strtok_r(NULL, " \t", &save));
    if (s == NULL) {
        send_linef(fd, "%d Token khong hop le, hay ket noi lai", RC_UNAUTHORIZED);
        return 0;
    }

    if (strcasecmp(cmd, "CHPASS") == 0) {
        char *oldp = strtok_r(NULL, " \t", &save);
        char *newp = strtok_r(NULL, " \t", &save);
        if (oldp == NULL || newp == NULL || strlen(newp) >= sizeof(d->password) || strpbrk(newp, "\r\n")) {
            send_linef(fd, "%d Cu phap: CHPASS <token> <mat khau cu> <mat khau moi>", RC_BAD_REQUEST);
        } else if (strcmp(oldp, d->password) != 0) {
            dev_log(d, "App %s doi mat khau that bai: sai mat khau cu", s->app_id);
            send_linef(fd, "%d Mat khau cu khong dung", RC_WRONG_PASSWORD);
        } else {
            Device pending = *d;
            strcpy(pending.password, newp);
            // Huy token cua cac app khac: ho phai ket noi lai bang mat khau moi
            for (int i = 0; i < MAX_SESSIONS; i++)
                if (&d->sessions[i] != s) pending.sessions[i].token[0] = '\0';
            if (commit_device_state(d, &pending, fd) < 0) return 0;
            dev_log(d, "App %s da doi mat khau", s->app_id);
            send_linef(fd, "%d Doi mat khau thanh cong", RC_OK);
        }
    } else if (strcasecmp(cmd, "POWER") == 0) {
        char *arg = strtok_r(NULL, " \t", &save);
        if (arg == NULL || (strcasecmp(arg, "ON") != 0 && strcasecmp(arg, "OFF") != 0)) {
            send_linef(fd, "%d Cu phap: POWER <token> ON|OFF", RC_BAD_REQUEST);
        } else {
            Device pending = *d;
            pending.power = strcasecmp(arg, "ON") == 0;
            if (pending.type == DEV_SENSOR && pending.power) pending.next_record = g_sim_min;
            if (commit_device_state(d, &pending, fd) < 0) return 0;
            dev_log(d, "App %s %s thiet bi", s->app_id, d->power ? "BAT" : "TAT");
            if (d->type == DEV_LIGHT) update_light(d);
            send_linef(fd, "%d Thiet bi da %s", RC_OK, d->power ? "BAT" : "TAT");
        }
    } else if (strcasecmp(cmd, "INFO") == 0) {
        send_info(d, fd);
    } else if (strcasecmp(cmd, "SET") == 0) {
        cmd_set(d, fd, &save, s);
    } else if (strcasecmp(cmd, "RESET") == 0) {
        Device pending = *d;
        dev_set_default_params(&pending);
        pending.next_record = g_sim_min + pending.interval;
        if (commit_device_state(d, &pending, fd) < 0) return 0;
        dev_log(d, "App %s khoi tao lai thong so mac dinh", s->app_id);
        if (d->type == DEV_LIGHT) update_light(d);
        send_linef(fd, "%d Da khoi tao thong so mac dinh", RC_OK);
    } else if (strcasecmp(cmd, "RUN") == 0) {
        cmd_run(d, fd, strtok_r(NULL, " \t", &save), s);
    } else if (strcasecmp(cmd, "LOG") == 0) {
        char *arg = strtok_r(NULL, " \t", &save);
        int n = arg ? atoi(arg) : 20;
        if (n < 1) n = 1;
        if (n > MAX_LOG_LINES) n = MAX_LOG_LINES;
        send_log(d, fd, n);
    }
    return 0;
}
