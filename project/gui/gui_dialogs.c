/* Cac hop thoai: quan ly vuon, quet thiet bi, doi mat khau, bat/tat ca vuon. */
#include "gui.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>

/* ===================== Ham dung chung ===================== */

static int run_message(GtkMessageType type, const char *title, const char *text, const char *yes){
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(app.window), GTK_DIALOG_MODAL, type,
                                            GTK_BUTTONS_NONE, "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", text);
    gtk_dialog_add_button(GTK_DIALOG(dlg), yes ? "Hủy" : "Đóng", GTK_RESPONSE_CANCEL);
    if (yes) gtk_dialog_add_button(GTK_DIALOG(dlg), yes, GTK_RESPONSE_OK);
    int r = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    return r;
}

gboolean ask(const char *title, const char *text, const char *yes){
    return run_message(GTK_MESSAGE_QUESTION, title, text, yes) == GTK_RESPONSE_OK;
}

void show_message(GtkMessageType type, const char *title, const char *text){
    run_message(type, title, text, NULL);
}

gboolean valid_name(const char *s, size_t cap){
    if (!*s || strlen(s) >= cap || strchr(s, '|')) return FALSE;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if (isspace(*p)) return FALSE;
    return TRUE;
}

/* Hop thoai nhap lieu voi 2 nut; noi dung dat vao *grid */
static GtkWidget *form_dialog(const char *title, const char *ok, GtkWidget **grid){
    GtkWidget *dlg = gtk_dialog_new_with_buttons(title, GTK_WINDOW(app.window),
                                                 GTK_DIALOG_MODAL | GTK_DIALOG_USE_HEADER_BAR,
                                                 "Hủy", GTK_RESPONSE_CANCEL, ok, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    add_class(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK), "suggested-action");
    *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(*grid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(*grid), 12);
    gtk_container_set_border_width(GTK_CONTAINER(*grid), 18);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), *grid);
    return dlg;
}

static GtkWidget *form_entry(GtkWidget *grid, int row, const char *label, const char *value, gboolean secret){
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e), value);
    gtk_entry_set_width_chars(GTK_ENTRY(e), 32);
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    gtk_entry_set_visibility(GTK_ENTRY(e), !secret);
    gtk_widget_set_hexpand(e, TRUE);
    gtk_grid_attach(GTK_GRID(grid), make_label(label, NULL), 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), e, 1, row, 1, 1);
    return e;
}

static GtkWidget *form_error(GtkWidget *grid, int row){
    GtkWidget *l = make_label("", "error");
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 48);
    gtk_grid_attach(GTK_GRID(grid), l, 0, row, 2, 1);
    return l;
}

/* ===================== Tao / sua / xoa vuon ===================== */

/* Tra ve NULL neu thanh cong, nguoc lai la ly do */
static const char *save_garden(const char *old_name, const char *name, const char *location){
    if (!valid_name(name, sizeof(((Garden *)0)->name)))
        return "Tên vườn phải khác rỗng, tối đa 31 byte, không chứa dấu cách hoặc ký tự '|'";
    if (strlen(location) >= sizeof(((Garden *)0)->location) || strpbrk(location, "|\r\n"))
        return "Vị trí tối đa 63 byte và không chứa ký tự '|'";
    if (!store_begin()) return "Không đọc được dữ liệu vườn";
    if (old_name ? store_update_garden(old_name, name, location) < 0
                 : store_add_garden(name, location) == NULL)
        return old_name ? "Tên vườn đã tồn tại hoặc vườn không còn" : "Tên vườn đã tồn tại hoặc danh sách đã đầy";
    return store_commit() ? NULL : "Không lưu được, hãy thử lại";
}

void dialog_garden(gboolean edit){
    Garden *g = edit ? store_find_garden(app.garden) : NULL;
    if (edit && g == NULL) return;
    char old_name[32] = "";
    if (g) g_strlcpy(old_name, g->name, sizeof(old_name));

    GtkWidget *grid;
    GtkWidget *dlg = form_dialog(edit ? "Sửa vườn" : "Tạo vườn mới", edit ? "Lưu" : "Tạo", &grid);
    GtkWidget *name = form_entry(grid, 0, "Tên vườn", g ? g->name : "", FALSE);
    GtkWidget *loc = form_entry(grid, 1, "Vị trí / mô tả", g ? g->location : "", FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(name), "Không chứa dấu cách");
    GtkWidget *error = form_error(grid, 2);
    gtk_widget_show_all(dlg);

    while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        const char *new_name = gtk_entry_get_text(GTK_ENTRY(name));
        const char *reason = save_garden(edit ? old_name : NULL, new_name, gtk_entry_get_text(GTK_ENTRY(loc)));
        if (reason) {
            gtk_label_set_text(GTK_LABEL(error), reason);
            continue;
        }
        g_strlcpy(app.garden, new_name, sizeof(app.garden));
        set_status(TRUE, edit ? "Đã cập nhật vườn %s" : "Đã tạo vườn %s", new_name);
        break;
    }
    gtk_widget_destroy(dlg);
    ui_rebuild();
}

void dialog_remove_garden(void){
    if (store_find_garden(app.garden) == NULL) return;
    char name[32];
    g_strlcpy(name, app.garden, sizeof(name));
    char *text = g_strdup_printf("Vườn %s và %d thiết bị trong vườn sẽ bị xóa khỏi ứng dụng.",
                                 name, store_count_devices(name));
    gboolean yes = ask("Xóa vườn?", text, "Xóa");
    g_free(text);
    if (!yes || !store_begin()) return;
    store_remove_garden(name);
    if (store_commit()) set_status(TRUE, "Đã xóa vườn %s", name);
    ui_rebuild();
}

/* ===================== Thiet bi: doi mat khau, chuyen, xoa ===================== */

static void password_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    (void)body;
    (void)data;
    if (code == RC_OK) set_status(TRUE, "%s: Đã đổi mật khẩu, các ứng dụng khác phải kết nối lại", id);
    else set_status(FALSE, "%s: Không đổi được mật khẩu. %s", id,
                    code == RC_WRONG_PASSWORD ? "Mật khẩu cũ không đúng" : reply_text(code, msg));
}

void dialog_password(void){
    char id[32];
    g_strlcpy(id, app.device, sizeof(id));
    GtkWidget *grid;
    GtkWidget *dlg = form_dialog("Đổi mật khẩu thiết bị", "Đổi mật khẩu", &grid);
    GtkWidget *oldp = form_entry(grid, 0, "Mật khẩu cũ", "", TRUE);
    GtkWidget *newp = form_entry(grid, 1, "Mật khẩu mới", "", TRUE);
    GtkWidget *again = form_entry(grid, 2, "Nhập lại mật khẩu mới", "", TRUE);
    GtkWidget *error = form_error(grid, 3);
    gtk_widget_show_all(dlg);

    while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        const char *o = gtk_entry_get_text(GTK_ENTRY(oldp)), *n = gtk_entry_get_text(GTK_ENTRY(newp));
        if (!valid_name(o, 64) || !valid_name(n, 64)) {
            gtk_label_set_text(GTK_LABEL(error), "Mật khẩu phải khác rỗng, tối đa 63 byte, không chứa dấu cách hoặc '|'");
            continue;
        }
        if (strcmp(n, gtk_entry_get_text(GTK_ENTRY(again))) != 0) {
            gtk_label_set_text(GTK_LABEL(error), "Mật khẩu nhập lại không khớp");
            continue;
        }
        CDevice *d = store_find_device(id);
        if (d && d->token[0]) {
            char *args = g_strdup_printf("%s %s", o, n);
            device_send(d, "CHPASS", args, password_reply, NULL);
            g_free(args);
        }
        break;
    }
    gtk_widget_destroy(dlg);
}

static GtkWidget *garden_combo(gboolean with_entry, const char *active){
    GtkWidget *c = with_entry ? gtk_combo_box_text_new_with_entry() : gtk_combo_box_text_new();
    for (int i = 0; i < g_ngardens; i++) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(c), g_gardens[i].name);
        if (strcmp(g_gardens[i].name, active) == 0) gtk_combo_box_set_active(GTK_COMBO_BOX(c), i);
    }
    return c;
}

void dialog_move_device(void){
    char id[32];
    g_strlcpy(id, app.device, sizeof(id));
    if (g_ngardens < 2) {
        show_message(GTK_MESSAGE_INFO, "Chưa có vườn khác", "Hãy tạo thêm một vườn trước khi chuyển thiết bị.");
        return;
    }
    GtkWidget *grid;
    GtkWidget *dlg = form_dialog("Chuyển thiết bị", "Chuyển", &grid);
    GtkWidget *combo = garden_combo(FALSE, app.garden);
    gtk_widget_set_hexpand(combo, TRUE);
    gtk_grid_attach(GTK_GRID(grid), make_label("Vườn đích", NULL), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), combo, 1, 0, 1, 1);
    gtk_widget_show_all(dlg);
    int r = gtk_dialog_run(GTK_DIALOG(dlg));
    char *target = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(combo));
    gtk_widget_destroy(dlg);

    if (r == GTK_RESPONSE_OK && target && store_begin()) {
        CDevice *d = store_find_device(id);
        Garden *g = store_find_garden(target);
        if (d == NULL || g == NULL) {
            set_status(FALSE, "Thiết bị hoặc vườn không còn trong danh sách");
        } else if (strcmp(d->garden, g->name) != 0) {
            g_strlcpy(d->garden, g->name, sizeof(d->garden));
            if (store_commit()) set_status(TRUE, "Đã chuyển %s sang vườn %s", id, target);
        }
        ui_rebuild();
    }
    g_free(target);
}

void dialog_remove_device(void){
    char id[32];
    g_strlcpy(id, app.device, sizeof(id));
    char *text = g_strdup_printf("%s sẽ bị xóa khỏi vườn %s. Thiết bị vẫn chạy và có thể quét để thêm lại.",
                                 id, app.garden);
    gboolean yes = ask("Xóa thiết bị khỏi vườn?", text, "Xóa");
    g_free(text);
    if (!yes || !store_begin()) return;
    CDevice *d = store_find_device(id);
    if (d) {
        store_remove_device(d);
        if (store_commit()) set_status(TRUE, "Đã xóa %s khỏi vườn", id);
    }
    ui_rebuild();
}

/* ===================== Bat / tat ca vuon ===================== */

typedef struct {
    int waiting, ok, failed, skipped;
    gboolean on;
    GString *detail;
} PowerAll;

static void power_all_finish(PowerAll *p){
    set_status(p->failed + p->skipped == 0, "%s cả vườn: %d thành công, %d thất bại, %d bỏ qua",
               p->on ? "Bật" : "Tắt", p->ok, p->failed, p->skipped);
    if (p->detail->len) show_message(GTK_MESSAGE_WARNING, "Một số thiết bị chưa đổi trạng thái", p->detail->str);
    g_string_free(p->detail, TRUE);
    g_free(p);
}

static void power_all_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    (void)body;
    PowerAll *p = data;
    if (code == RC_OK) p->ok++;
    else {
        p->failed++;
        g_string_append_printf(p->detail, "%s: %s\n", id, reply_text(code, msg));
    }
    if (--p->waiting == 0) power_all_finish(p);
}

void dialog_power_all(gboolean on){
    char garden[32];
    g_strlcpy(garden, app.garden, sizeof(garden));
    int count = store_count_devices(garden);
    if (count == 0) return;
    char *text = g_strdup_printf("Lệnh sẽ được gửi tới %d thiết bị trong vườn %s.%s", count, garden,
                                 on ? " Khi bật, các cơ chế tự động và lịch đã lưu sẽ hoạt động trở lại." : "");
    gboolean yes = ask(on ? "Bật tất cả thiết bị?" : "Tắt tất cả thiết bị?", text, on ? "Bật tất cả" : "Tắt tất cả");
    g_free(text);
    if (!yes) return;

    PowerAll *p = g_new0(PowerAll, 1);
    p->on = on;
    p->detail = g_string_new(NULL);
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, garden) != 0) continue;
        if (!d->token[0]) {
            p->skipped++;
            g_string_append_printf(p->detail, "%s: chưa kết nối\n", d->id);
            continue;
        }
        p->waiting++;
        device_send(d, "POWER", on ? "ON" : "OFF", power_all_reply, p);
    }
    if (p->waiting == 0) power_all_finish(p);
}

/* ===================== Quet thiet bi ===================== */

enum { COL_PICK, COL_ID, COL_TYPE, COL_ADDR, COL_POWER, COL_SERVER, COL_GARDEN, COL_INDEX, N_COLS };

/* Song toi khi hop thoai dong VA luong quet xong (ref-count) */
typedef struct {
    gatomicrefcount refs;
    gboolean closed;
    GtkWidget *addr, *port, *scan, *spinner, *note, *garden;
    GtkListStore *list;
    Found found[MAX_FOUND];
    int n;
} ScanDlg;

typedef struct {
    char bcast[64];
    int port;
    int error;              // errno, 0 neu quet duoc
    Found found[MAX_FOUND];
    int n;
} ScanJob;

static void scan_unref(ScanDlg *s){
    if (g_atomic_ref_count_dec(&s->refs)) g_free(s);
}

static void scan_run(GTask *task, gpointer source, gpointer data, GCancellable *cancel){
    (void)source;
    (void)cancel;
    ScanJob *j = data;
    int fd = scan_open(j->bcast, j->port, app.app_id);
    if (fd < 0) j->error = errno;
    else j->n = scan_collect(fd, j->found, MAX_FOUND, SCAN_TIMEOUT_MS);
    g_task_return_boolean(task, TRUE);
}

/* Thiet bi da luu nhung doi IP/cong (khong tinh thiet bi khac trung ID) */
static gboolean moved(const ScanJob *j, int i, const CDevice *d){
    const Found *f = &j->found[i];
    return (strcmp(d->ip, f->ip) != 0 || d->port != f->port) && scan_same_device(j->found, j->n, i, d->garden);
}

static void update_addresses(const ScanJob *j){
    gboolean stale = FALSE;
    for (int i = 0; i < j->n; i++) {
        CDevice *d = store_find_device(j->found[i].id);
        if (d && moved(j, i, d)) stale = TRUE;
    }
    if (!stale || !store_begin()) return;
    for (int i = 0; i < j->n; i++) {
        const Found *f = &j->found[i];
        CDevice *d = store_find_device(f->id);
        if (d && moved(j, i, d)) store_add_device(d->garden, f->id, f->type, f->ip, f->port);
    }
    store_commit();
    ui_rebuild();
}

static void scan_done(GObject *source, GAsyncResult *res, gpointer data){
    (void)source;
    ScanDlg *s = data;
    ScanJob *j = g_task_get_task_data(G_TASK(res));
    update_addresses(j);
    if (s->closed) {
        scan_unref(s);
        return;
    }
    memcpy(s->found, j->found, sizeof(s->found));
    s->n = j->n;
    gtk_list_store_clear(s->list);
    gboolean named = FALSE, clash = FALSE;
    for (int i = 0; i < j->n; i++) {
        const Found *f = &j->found[i];
        CDevice *d = store_find_device(f->id);
        char addr[80];
        g_snprintf(addr, sizeof(addr), "%s:%d", f->ip, f->port);
        gboolean other = d && (strcmp(d->ip, f->ip) != 0 || d->port != f->port);
        char *saved = other ? g_strdup_printf("%s (địa chỉ khác)", d->garden) : g_strdup(d ? d->garden : "(mới)");
        if (f->garden[0]) named = TRUE;
        if (other) clash = TRUE;
        gtk_list_store_insert_with_values(s->list, NULL, -1, COL_PICK, d == NULL, COL_ID, f->id,
                                          COL_TYPE, type_name(f->type), COL_ADDR, addr,
                                          COL_POWER, strcmp(f->power, "ON") == 0 ? "Bật" : "Tắt",
                                          COL_SERVER, f->garden[0] ? f->garden : "-",
                                          COL_GARDEN, saved, COL_INDEX, i, -1);
        g_free(saved);
    }
    // Server co khai bao ten vuon: de trong o "Them vao vuon" de dung ten do
    GtkWidget *entry = gtk_bin_get_child(GTK_BIN(s->garden));
    if (named && strcmp(gtk_entry_get_text(GTK_ENTRY(entry)), app.garden) == 0)
        gtk_entry_set_text(GTK_ENTRY(entry), "");
    char *note;
    if (j->error) note = g_strdup_printf("Không gửi được gói tin quét: %s", g_strerror(j->error));
    else if (j->n == 0) note = g_strdup("Không tìm thấy thiết bị nào. Hãy thử nhập IP của máy chạy garden_sim.");
    else if (clash) note = g_strdup("Có thiết bị trùng ID với thiết bị đã lưu ở địa chỉ khác. "
                                    "Chỉ chọn nếu muốn thay bằng thiết bị vừa quét.");
    else note = g_strdup_printf("Tìm thấy %d thiết bị. Chọn thiết bị cần thêm rồi chọn vườn.", j->n);
    gtk_label_set_text(GTK_LABEL(s->note), note);
    g_free(note);
    gtk_spinner_stop(GTK_SPINNER(s->spinner));
    gtk_widget_set_sensitive(s->scan, TRUE);
    scan_unref(s);
}

static void scan_start(GtkWidget *w, gpointer data){
    (void)w;
    ScanDlg *s = data;
    if (!gtk_widget_get_sensitive(s->scan)) return;
    ScanJob *j = g_new0(ScanJob, 1);
    char *addr = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(s->addr))));
    g_strlcpy(j->bcast, addr, sizeof(j->bcast));
    g_free(addr);
    j->port = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s->port));
    // nho lai cho lan quet sau
    g_strlcpy(app.bcast, j->bcast, sizeof(app.bcast));
    app.scan_port = j->port;

    gtk_widget_set_sensitive(s->scan, FALSE);
    gtk_spinner_start(GTK_SPINNER(s->spinner));
    gtk_label_set_text(GTK_LABEL(s->note), "Đang quét...");
    g_atomic_ref_count_inc(&s->refs);
    GTask *task = g_task_new(NULL, NULL, scan_done, s);
    g_task_set_task_data(task, j, g_free);
    g_task_run_in_thread(task, scan_run);
    g_object_unref(task);
}

static void on_pick(GtkCellRendererToggle *cell, char *path, gpointer data){
    (void)cell;
    ScanDlg *s = data;
    GtkTreeIter it;
    gboolean on;
    if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(s->list), &it, path)) return;
    gtk_tree_model_get(GTK_TREE_MODEL(s->list), &it, COL_PICK, &on, -1);
    gtk_list_store_set(s->list, &it, COL_PICK, !on, -1);
}

/* Them cac thiet bi da danh dau; garden rong = dung ten vuon do server khai bao. Tra ve NULL neu thanh cong, nguoc lai la ly do */
static const char *scan_add(ScanDlg *s, const char *chosen){
    static const char *const bad_name =
        "Hãy chọn vườn, hoặc nhập tên vườn mới (tối đa 31 byte, không dấu cách)";
    if (!store_begin()) return "Không đọc được dữ liệu vườn";
    const char *garden = chosen;
    int added = 0;
    gboolean full = FALSE, several = FALSE;
    GtkTreeModel *m = GTK_TREE_MODEL(s->list);
    GtkTreeIter it;
    for (gboolean ok = gtk_tree_model_get_iter_first(m, &it); ok; ok = gtk_tree_model_iter_next(m, &it)) {
        gboolean pick;
        int i;
        gtk_tree_model_get(m, &it, COL_PICK, &pick, COL_INDEX, &i, -1);
        if (!pick) continue;
        const Found *f = &s->found[i];
        if (added > 0 && !chosen[0] && strcmp(garden, f->garden) != 0) several = TRUE;
        garden = chosen[0] ? chosen : f->garden;
        if (!valid_name(garden, sizeof(((Garden *)0)->name))) return bad_name;
        if (!store_find_garden(garden) && !store_add_garden(garden, "")) return "Danh sách vườn đã đầy";
        if (store_add_device(garden, f->id, f->type, f->ip, f->port)) added++;
        else full = TRUE;
    }
    if (added == 0) return full ? "Danh sách thiết bị đã đầy" : "Chưa chọn thiết bị nào";
    if (!store_commit()) return "Không lưu được, hãy thử lại";
    g_strlcpy(app.garden, garden, sizeof(app.garden));
    set_status(!full, "Đã thêm %d thiết bị vào vườn %s%s", added, several ? "theo tên trên server" : garden,
               full ? ", số còn lại không thêm được vì danh sách đã đầy" : "");
    return NULL;
}

void dialog_scan(void){
    ScanDlg *s = g_new0(ScanDlg, 1);
    g_atomic_ref_count_init(&s->refs);
    GtkWidget *grid;
    GtkWidget *dlg = form_dialog("Quét thiết bị", "Thêm vào vườn", &grid);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    s->addr = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(s->addr), app.bcast);
    gtk_widget_set_tooltip_text(s->addr, "Địa chỉ broadcast, hoặc IP của máy chạy garden_sim");
    g_signal_connect(s->addr, "activate", G_CALLBACK(scan_start), s);
    s->port = gtk_spin_button_new_with_range(1, 65535, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s->port), app.scan_port);
    s->scan = gtk_button_new_with_label("Quét lại");
    g_signal_connect(s->scan, "clicked", G_CALLBACK(scan_start), s);
    s->spinner = gtk_spinner_new();
    gtk_box_pack_start(GTK_BOX(bar), make_label("Địa chỉ quét", NULL), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), s->addr, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(bar), make_label("Cổng UDP", NULL), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), s->port, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), s->scan, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), s->spinner, FALSE, FALSE, 0);
    gtk_grid_attach(GTK_GRID(grid), bar, 0, 0, 2, 1);

    s->list = gtk_list_store_new(N_COLS, G_TYPE_BOOLEAN, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT);
    GtkWidget *view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(s->list));
    GtkCellRenderer *toggle = gtk_cell_renderer_toggle_new();
    g_signal_connect(toggle, "toggled", G_CALLBACK(on_pick), s);
    gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, "Chọn", toggle, "active", COL_PICK, NULL);
    static const char *const titles[] = { "ID", "Loại", "Địa chỉ", "Nguồn", "Vườn trên server", "Đã lưu trong vườn" };
    for (int i = 0; i < 6; i++)
        gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(view), -1, titles[i],
                                                    gtk_cell_renderer_text_new(), "text", COL_ID + i, NULL);
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_widget_set_size_request(sw, 760, 260);
    gtk_widget_set_vexpand(sw, TRUE);
    gtk_container_add(GTK_CONTAINER(sw), view);
    gtk_grid_attach(GTK_GRID(grid), sw, 0, 1, 2, 1);

    s->note = make_label("", "dim-label");
    gtk_grid_attach(GTK_GRID(grid), s->note, 0, 2, 2, 1);
    s->garden = garden_combo(TRUE, app.garden);
    gtk_widget_set_hexpand(s->garden, TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(s->garden))), "Để trống = dùng tên vườn trên server");
    gtk_entry_set_activates_default(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(s->garden))), TRUE);
    gtk_grid_attach(GTK_GRID(grid), make_label("Thêm vào vườn", NULL), 0, 3, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), s->garden, 1, 3, 1, 1);
    GtkWidget *error = form_error(grid, 4);
    gtk_widget_show_all(dlg);
    scan_start(NULL, s);

    while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        char *garden = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(s->garden));
        const char *reason = scan_add(s, garden ? garden : "");
        g_free(garden);
        if (reason == NULL) break;
        // bo cac thay doi do dang trong bo nho
        store_begin();
        gtk_label_set_text(GTK_LABEL(error), reason);
    }
    s->closed = TRUE;
    gtk_widget_destroy(dlg);
    g_object_unref(s->list);
    scan_unref(s);
    ui_rebuild();
}
