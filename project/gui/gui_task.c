/*
 * Goi thiet bi o luong phu (GTask) de giao dien khong bi treo khi cho mang.
 * Luong phu chi dung ban sao dia chi/token trong Job, khong dung toi du lieu vuon;
 * ket qua duoc xu ly tro lai o luong giao dien.
 */
#include "gui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char id[32], type[16], ip[64], token[40];
    int port;
    char *cmd;
    gboolean verify;        // kiem tra dung thiet bi truoc khi gui lenh
    gboolean read_only;     // lenh khong lam doi trang thai thiet bi
    unsigned version;
    ReplyFn fn;
    gpointer data;

    int code;
    char msg[MAX_LINE];
    GString *body;
} Job;

static void job_free(gpointer p){
    Job *j = p;
    g_free(j->cmd);
    if (j->body) g_string_free(j->body, TRUE);
    g_free(j);
}

/* ===================== So lieu moi nhat ===================== */

Live *live_get(const char *id){
    static GHashTable *table;
    if (table == NULL) table = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    Live *l = g_hash_table_lookup(table, id);
    if (l == NULL) {
        l = g_new0(Live, 1);
        g_hash_table_insert(table, g_strdup(id), l);
    }
    return l;
}

const char *live_value(const char *id, const char *key){
    Live *l = live_get(id);
    for (int i = 0; i < l->n; i++)
        if (strcmp(l->kv[i].key, key) == 0) return l->kv[i].val;
    return NULL;
}

const char *reply_text(int code, const char *msg){
    switch (code) {
    case CODE_NO_REPLY:     return "Không kết nối được tới thiết bị";
    case CODE_WRONG_DEV:    return "Địa chỉ này đang thuộc về thiết bị khác, hãy quét lại";
    case CODE_NOT_SAVED:    return "Không lưu được phiên kết nối, hãy thử lại";
    case RC_UNAUTHORIZED:   return "Phiên không còn hiệu lực, hãy nhập lại mật khẩu";
    case RC_WRONG_PASSWORD: return "Sai mật khẩu";
    case RC_DEVICE_OFF:     return "Thiết bị đang tắt";
    default:                return msg;
    }
}

/* ===================== Luong phu ===================== */

/* INFO phai tra ve dung ID va loai: IP/cong co the da thuoc ve thiet bi khac */
static gboolean info_matches(const Job *j, const char *info){
    char copy[MAX_LINE];
    KV kv[MAX_KV];
    snprintf(copy, sizeof(copy), "%s", info);
    int n = parse_kv(copy, kv, MAX_KV);
    return strcmp(kv_get(kv, n, "id"), j->id) == 0 && strcmp(kv_get(kv, n, "type"), j->type) == 0;
}

static void job_talk(Job *j, Link *l){
    if (j->verify) {
        char info[64];
        snprintf(info, sizeof(info), "INFO %s", j->token);
        j->code = link_request(l, j->msg, sizeof(j->msg), info);
        if (j->code != RC_OK) return;
        if (!info_matches(j, j->msg)) {
            j->code = CODE_WRONG_DEV;
            return;
        }
    }
    j->code = link_request(l, j->msg, sizeof(j->msg), j->cmd);
    if (j->code != RC_LIST) return;

    j->body = g_string_new(NULL);
    char line[MAX_LINE];
    for (int i = atoi(j->msg); i > 0; i--) {
        if (link_read_line(l, line, sizeof(line)) != 1) {
            j->code = CODE_NO_REPLY;
            return;
        }
        g_string_append_printf(j->body, "%s\n", line);
    }
}

static void job_run(GTask *task, gpointer source, gpointer data, GCancellable *cancel){
    (void)source;
    (void)cancel;
    Job *j = data;
    Link l;
    j->code = CODE_NO_REPLY;
    if (link_connect(&l, j->ip, j->port) == 0) {
        job_talk(j, &l);
        link_close(&l);
    }
    g_task_return_boolean(task, TRUE);
}

/* ===================== Xu ly ket qua (luong giao dien) ===================== */

/* Token bi tu choi: xoa, tru khi nguoi dung da ket noi lai va co token moi */
static void drop_token(const Job *j){
    CDevice *d = store_find_device(j->id);
    if (d == NULL || strcmp(d->token, j->token) != 0 || !store_begin()) return;
    d = store_find_device(j->id);
    if (d && strcmp(d->token, j->token) == 0) {
        d->token[0] = '\0';
        store_commit();
    }
    set_status(FALSE, "%s: %s", j->id, reply_text(RC_UNAUTHORIZED, ""));
    ui_rebuild();
}

static Job *job_new(const CDevice *d, ReplyFn fn, gpointer data){
    Job *j = g_new0(Job, 1);
    snprintf(j->id, sizeof(j->id), "%s", d->id);
    snprintf(j->type, sizeof(j->type), "%s", d->type);
    snprintf(j->ip, sizeof(j->ip), "%s", d->ip);
    snprintf(j->token, sizeof(j->token), "%s", d->token);
    j->port = d->port;
    j->fn = fn;
    j->data = data;
    j->version = live_get(d->id)->version;
    return j;
}

static void job_start(Job *j, GAsyncReadyCallback done){
    GTask *task = g_task_new(NULL, NULL, done, NULL);
    g_task_set_task_data(task, j, job_free);
    g_task_run_in_thread(task, job_run);
    g_object_unref(task);
}

static void send_done(GObject *source, GAsyncResult *res, gpointer unused){
    (void)source;
    (void)unused;
    Job *j = g_task_get_task_data(G_TASK(res));
    Live *l = live_get(j->id);
    if (!j->read_only) {
        l->commands--;
        l->version++;
    }
    if (j->code == RC_UNAUTHORIZED) drop_token(j);
    if (j->fn) j->fn(j->id, j->code, j->msg, j->body ? j->body->str : NULL, j->data);
    if (j->read_only) return;
    ui_refresh();
    poll_garden();
}

void device_send(const CDevice *d, const char *verb, const char *args, ReplyFn fn, gpointer data){
    Job *j = job_new(d, fn, data);
    j->cmd = args && *args ? g_strdup_printf("%s %s %s", verb, d->token, args)
                           : g_strdup_printf("%s %s", verb, d->token);
    j->verify = TRUE;
    j->read_only = strcmp(verb, "LOG") == 0;
    if (!j->read_only) live_get(d->id)->commands++;
    job_start(j, send_done);
}

static void connect_done(GObject *source, GAsyncResult *res, gpointer unused){
    (void)source;
    (void)unused;
    Job *j = g_task_get_task_data(G_TASK(res));
    char token[40], id[32], type[16];
    if (j->code == RC_OK) {
        if (sscanf(j->msg, "%39s %31s %15s", token, id, type) != 3) {
            j->code = CODE_NO_REPLY;
        } else if (strcmp(id, j->id) != 0 || strcmp(type, j->type) != 0) {
            j->code = CODE_WRONG_DEV;
        } else {
            CDevice *d = store_begin() ? store_find_device(j->id) : NULL;
            if (d) snprintf(d->token, sizeof(d->token), "%s", token);
            if (d == NULL || !store_commit()) j->code = CODE_NOT_SAVED;
            live_get(j->id)->state = LIVE_WAITING;
            live_get(j->id)->version++;
            ui_rebuild();
            poll_garden();
        }
    }
    if (j->fn) j->fn(j->id, j->code, j->msg, NULL, j->data);
}

void device_connect(const CDevice *d, const char *password, ReplyFn fn, gpointer data){
    Job *j = job_new(d, fn, data);
    j->cmd = g_strdup_printf("CONNECT %s %s", app.app_id, password);
    job_start(j, connect_done);
}

static void poll_done(GObject *source, GAsyncResult *res, gpointer unused){
    (void)source;
    (void)unused;
    Job *j = g_task_get_task_data(G_TASK(res));
    Live *l = live_get(j->id);
    l->polling = FALSE;
    if (j->version != l->version) {     // co lenh moi hoan tat trong luc cho: so lieu nay da cu
        poll_garden();
        return;
    }
    if (j->code == RC_UNAUTHORIZED) {
        drop_token(j);
        return;
    }
    if (j->code == RC_OK && info_matches(j, j->msg)) {
        l->n = parse_kv(j->msg, l->kv, MAX_KV);
        l->state = LIVE_ONLINE;
    } else {
        l->state = LIVE_OFFLINE;
    }
    ui_refresh();
}

void poll_garden(void){
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        Live *l = live_get(d->id);
        if (strcmp(d->garden, app.garden) != 0 || !d->token[0] || l->polling) continue;
        Job *j = job_new(d, NULL, NULL);
        j->cmd = g_strdup_printf("INFO %s", d->token);
        l->polling = TRUE;
        job_start(j, poll_done);
    }
}
