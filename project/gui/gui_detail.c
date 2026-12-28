/* Khung ben phai: thong tin, dieu khien truc tiep, thong so va nhat ky cua thiet bi dang chon. */
#include "gui.h"

#include <stdlib.h>
#include <string.h>

#define MAX_PARAMS 5
#define LOG_LINES "100"

static const struct {
    const char *type, *key, *label;
} LABELS[] = {
    { NULL, "power", "Nguồn" },
    { NULL, "day", "Ngày (mô phỏng)" },
    { NULL, "time", "Giờ (mô phỏng)" },
    { NULL, "interval", "Chu kỳ ghi nhận T (phút)" },
    { NULL, "last_record", "Lần ghi nhận gần nhất" },
    { NULL, "humidity", "Độ ẩm đất (%)" },
    { NULL, "n", "Đạm N (mg/kg)" },
    { NULL, "p", "Lân P (mg/kg)" },
    { NULL, "k", "Kali K (mg/kg)" },
    { NULL, "hmin", "Độ ẩm tối thiểu Hmin (%)" },
    { NULL, "hmax", "Độ ẩm tối đa Hmax (%)" },
    { TYPE_PUMP, "vol", "Lượng nước mỗi lần V (lít)" },
    { TYPE_PUMP, "times", "Lịch tưới" },
    { NULL, "total_water", "Tổng nước đã tưới (lít)" },
    { NULL, "nmin", "Đạm tối thiểu Nmin" },
    { NULL, "pmin", "Lân tối thiểu Pmin" },
    { NULL, "kmin", "Kali tối thiểu Kmin" },
    { NULL, "conc", "Nồng độ phân C (g/lít)" },
    { TYPE_FERTILIZER, "vol", "Lượng nước hòa phân V (lít)" },
    { NULL, "total_fert", "Tổng phân đã bón (g)" },
    { NULL, "watt", "Công suất đèn P (W)" },
    { TYPE_LIGHT, "times", "Lịch chiếu sáng" },
    { NULL, "light", "Trạng thái đèn" },
    { NULL, "manual_min", "Bật thủ công còn lại (phút)" },
    { NULL, "energy_wh", "Điện năng tiêu thụ (Wh)" },
};

static const struct {
    const char *type, *key, *hint;
} PARAMS[] = {
    { TYPE_SENSOR, "interval", "1 đến 1440" },
    { TYPE_PUMP, "hmin", "0 đến 100, nhỏ hơn Hmax" },
    { TYPE_PUMP, "hmax", "0 đến 100" },
    { TYPE_PUMP, "vol", "0.1 đến 1000" },
    { TYPE_PUMP, "times", "VD 06:00,17:00. Để trống = xóa lịch" },
    { TYPE_FERTILIZER, "nmin", "0 đến 1000" },
    { TYPE_FERTILIZER, "pmin", "0 đến 1000" },
    { TYPE_FERTILIZER, "kmin", "0 đến 1000" },
    { TYPE_FERTILIZER, "conc", "0.1 đến 100" },
    { TYPE_FERTILIZER, "vol", "0.1 đến 1000" },
    { TYPE_LIGHT, "watt", "1 đến 10000" },
    { TYPE_LIGHT, "times", "VD 18:00-22:00. Để trống = xóa lịch" },
};

static struct {
    GtkWidget *root;
    char id[32];                    // thiet bi dang hien thi
    gboolean connected;
    GtkWidget *info_grid;
    GtkWidget *info_values[MAX_KV];
    char info_keys[MAX_KV][32];
    int n_info;
    GtkWidget *amount;              // so lit / so phut de dieu khien truc tiep
    GtkWidget *entries[MAX_PARAMS];
    const char *keys[MAX_PARAMS];
    char loaded[MAX_PARAMS][128];   // gia tri luc dien form, de chi gui nhung gi nguoi dung sua
    int n_params;
    gboolean form_loaded;           // da dien gia tri hien tai vao form thong so
    GtkWidget *log_view, *log_auto, *log_count;
    guint log_generation;
    gboolean log_visible, log_loading;
    GtkWidget *password, *connect_button;
} ui;

static const char *label_for(const char *type, const char *key){
    for (size_t i = 0; i < G_N_ELEMENTS(LABELS); i++)
        if (strcmp(LABELS[i].key, key) == 0 && (LABELS[i].type == NULL || strcmp(LABELS[i].type, type) == 0))
            return LABELS[i].label;
    return key;
}

static const char *display_value(const char *key, const char *val){
    if (strcmp(val, "ON") == 0) return "Bật";
    if (strcmp(val, "OFF") == 0) return "Tắt";
    if (strcmp(val, "none") == 0) return strcmp(key, "times") == 0 ? "Không có" : "Chưa có";
    return val;
}

static CDevice *current(void){
    return store_find_device(ui.id);
}

/* Bao ket qua 1 lenh len thanh trang thai; data = mo ta viec da lam (chuoi hang) */
static void report(const char *id, int code, const char *msg, const char *body, gpointer data){
    (void)body;
    if (code == RC_OK) set_status(TRUE, "%s: %s", id, (const char *)data);
    else set_status(FALSE, "%s: %s", id, reply_text(code, msg));
}

/* ===================== Ket noi ===================== */

static void connect_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    (void)body;
    (void)data;
    if (code == RC_OK) set_status(TRUE, "Đã kết nối tới %s", id);
    else set_status(FALSE, "%s: %s", id, reply_text(code, msg));
    if (ui.connect_button && strcmp(ui.id, id) == 0) {
        gtk_widget_set_sensitive(ui.connect_button, TRUE);
        gtk_widget_grab_focus(ui.password);
    }
}

static void on_connect(GtkWidget *w, gpointer data){
    (void)w;
    (void)data;
    CDevice *d = current();
    if (d == NULL || !gtk_widget_get_sensitive(ui.connect_button)) return;
    const char *pass = gtk_entry_get_text(GTK_ENTRY(ui.password));
    if (!valid_name(pass, 64)) {
        set_status(FALSE, "Mật khẩu không được rỗng, chứa dấu cách hoặc quá dài");
        return;
    }
    gtk_widget_set_sensitive(ui.connect_button, FALSE);
    set_status(TRUE, "Đang kết nối tới %s...", d->id);
    device_connect(d, pass, connect_reply, NULL);
}

static GtkWidget *build_connect_page(void){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    GtkWidget *l = make_label("Nhập mật khẩu của thiết bị để xem thông tin và điều khiển.", "dim-label");
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);

    ui.password = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(ui.password), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(ui.password), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui.password), "Mật khẩu thiết bị");
    g_signal_connect(ui.password, "activate", G_CALLBACK(on_connect), NULL);
    gtk_box_pack_start(GTK_BOX(box), ui.password, FALSE, FALSE, 0);

    ui.connect_button = gtk_button_new_with_label("Kết nối");
    add_class(ui.connect_button, "suggested-action");
    g_signal_connect(ui.connect_button, "clicked", G_CALLBACK(on_connect), NULL);
    gtk_box_pack_start(GTK_BOX(box), ui.connect_button, FALSE, FALSE, 0);
    return box;
}

/* ===================== Tab thong tin ===================== */

static GtkWidget *scrolled(GtkWidget *child){
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), child);
    return sw;
}

static GtkWidget *build_info_tab(void){
    ui.info_grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(ui.info_grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(ui.info_grid), 16);
    gtk_container_set_border_width(GTK_CONTAINER(ui.info_grid), 16);
    return scrolled(ui.info_grid);
}

static void add_info_row(const char *type, const char *key){
    int row = ui.n_info++;
    g_strlcpy(ui.info_keys[row], key, sizeof(ui.info_keys[row]));
    GtkWidget *name = make_label(label_for(type, key), "dim-label");
    gtk_widget_set_hexpand(name, TRUE);
    ui.info_values[row] = make_label("", "value");
    gtk_label_set_xalign(GTK_LABEL(ui.info_values[row]), 1);
    gtk_label_set_line_wrap(GTK_LABEL(ui.info_values[row]), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(ui.info_values[row]), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(ui.info_values[row]), 18);
    gtk_grid_attach(GTK_GRID(ui.info_grid), name, 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(ui.info_grid), ui.info_values[row], 1, row, 1, 1);
    gtk_widget_show_all(ui.info_grid);
}

static void refresh_info(const CDevice *d){
    Live *l = live_get(d->id);
    for (int i = 0; i < l->n; i++) {
        const char *key = l->kv[i].key;
        if (strcmp(key, "id") == 0 || strcmp(key, "type") == 0) continue;
        int row = 0;
        while (row < ui.n_info && strcmp(ui.info_keys[row], key) != 0) row++;
        if (row == MAX_KV) continue;
        if (row == ui.n_info) add_info_row(d->type, key);
        gtk_label_set_text(GTK_LABEL(ui.info_values[row]), display_value(key, l->kv[i].val));
    }
}

/* ===================== Tab dieu khien ===================== */

static void on_run(GtkWidget *w, gpointer done_text){
    (void)w;
    CDevice *d = current();
    if (d == NULL) return;
    char *arg = NULL;
    if (ui.amount) {
        gtk_spin_button_update(GTK_SPIN_BUTTON(ui.amount));
        arg = g_strdup_printf("%g", gtk_spin_button_get_value(GTK_SPIN_BUTTON(ui.amount)));
    }
    device_send(d, "RUN", arg, report, done_text);
    g_free(arg);
}

static void on_cancel_light(GtkWidget *w, gpointer data){
    (void)w;
    (void)data;
    CDevice *d = current();
    if (d) device_send(d, "RUN", "0", report, "Đã hủy bật đèn thủ công");
}

static void add_run(GtkWidget *box, const char *note, const char *unit, double lo, double hi, double value,
                    const char *button, const char *done_text){
    GtkWidget *l = make_label(note, "dim-label");
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 40);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    if (unit) {
        GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        ui.amount = gtk_spin_button_new_with_range(lo, hi, 1);
        gtk_spin_button_set_digits(GTK_SPIN_BUTTON(ui.amount), lo > 0 ? 1 : 0);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui.amount), value);
        gtk_box_pack_start(GTK_BOX(line), ui.amount, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(line), make_label(unit, NULL), FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), line, FALSE, FALSE, 0);
    }
    GtkWidget *b = gtk_button_new_with_label(button);
    add_class(b, "suggested-action");
    g_signal_connect(b, "clicked", G_CALLBACK(on_run), (gpointer)done_text);
    gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
}

static GtkWidget *build_run_tab(const CDevice *d){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    ui.amount = NULL;
    if (strcmp(d->type, TYPE_SENSOR) == 0) {
        add_run(box, "Yêu cầu cảm biến đo và ghi nhận ngay, không chờ hết chu kỳ T.", NULL, 0, 0, 0,
                "Đo ngay", "Đã đo xong");
    } else if (strcmp(d->type, TYPE_PUMP) == 0) {
        add_run(box, "Tưới ngay một lần. Lịch tưới và tưới tự động vẫn chạy bình thường.", "lít", 0.1, 1000, 10,
                "Tưới ngay", "Đã tưới xong");
    } else if (strcmp(d->type, TYPE_FERTILIZER) == 0) {
        add_run(box, "Bón ngay một lần với nồng độ C đang thiết lập.", "lít", 0.1, 1000, 5,
                "Bón ngay", "Đã bón phân xong");
    } else if (strcmp(d->type, TYPE_LIGHT) == 0) {
        add_run(box, "Bật đèn thủ công trong một khoảng thời gian mô phỏng, song song với lịch.", "phút",
                0, 1440, 60, "Bật đèn", "Đã đặt thời gian bật đèn thủ công");
        GtkWidget *b = gtk_button_new_with_label("Hủy bật thủ công");
        g_signal_connect(b, "clicked", G_CALLBACK(on_cancel_light), NULL);
        gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
    }
    return box;
}

/* ===================== Tab thong so ===================== */

static const char *form_value(const char *key){
    const char *v = live_value(ui.id, key);
    if (v == NULL || (strcmp(key, "times") == 0 && strcmp(v, "none") == 0)) return "";
    return v;
}

static void load_form(void){
    if (live_get(ui.id)->state != LIVE_ONLINE) return;
    for (int i = 0; i < ui.n_params; i++) {
        g_strlcpy(ui.loaded[i], form_value(ui.keys[i]), sizeof(ui.loaded[i]));
        gtk_entry_set_text(GTK_ENTRY(ui.entries[i]), ui.loaded[i]);
    }
    // luong tuoi/bon mac dinh cho dieu khien truc tiep
    const char *vol = live_value(ui.id, "vol");
    if (ui.amount && vol && !ui.form_loaded)
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(ui.amount), g_ascii_strtod(vol, NULL));
    ui.form_loaded = TRUE;
}

/* Thong so da doi tren thiet bi: lan INFO tiep theo dien lai form */
static void params_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    if (code == RC_OK && strcmp(id, ui.id) == 0) {
        ui.form_loaded = FALSE;
        live_get(id)->state = LIVE_WAITING;
    }
    report(id, code, msg, body, data);
}

static void on_save_params(GtkWidget *w, gpointer data){
    (void)w;
    (void)data;
    CDevice *d = current();
    if (d == NULL) return;
    if (!ui.form_loaded) {
        set_status(FALSE, "Chưa đọc được thông số hiện tại của thiết bị");
        return;
    }
    GString *args = g_string_new(NULL);
    for (int i = 0; i < ui.n_params; i++) {
        // cho phep go "06:00, 17:00": bo khoang trang vi giao thuc dung no de tach tham so
        char **parts = g_strsplit_set(gtk_entry_get_text(GTK_ENTRY(ui.entries[i])), " \t\r\n", -1);
        char *val = g_strjoinv("", parts);
        g_strfreev(parts);
        gboolean is_times = strcmp(ui.keys[i], "times") == 0;
        if (!*val && !is_times) {
            set_status(FALSE, "Chưa nhập: %s", label_for(d->type, ui.keys[i]));
            g_free(val);
            g_string_free(args, TRUE);
            return;
        }
        if (strcmp(val, ui.loaded[i]) != 0)
            g_string_append_printf(args, "%s%s=%s", args->len ? " " : "", ui.keys[i], *val ? val : "none");
        g_free(val);
    }
    if (args->len == 0) set_status(TRUE, "Không có thay đổi");
    else device_send(d, "SET", args->str, params_reply, "Đã lưu thông số");
    g_string_free(args, TRUE);
}

static void on_reset_params(GtkWidget *w, gpointer data){
    (void)w;
    (void)data;
    char *text = g_strdup_printf("Đặt lại mọi thông số và lịch của %s về mặc định?", ui.id);
    gboolean yes = ask("Khôi phục mặc định", text, "Khôi phục");
    g_free(text);
    CDevice *d = current();
    if (yes && d) device_send(d, "RESET", NULL, params_reply, "Đã khôi phục thông số mặc định");
}

static void on_reload_params(GtkWidget *w, gpointer data){
    (void)w;
    (void)data;
    load_form();
}

static GtkWidget *build_params_tab(const CDevice *d){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    ui.n_params = 0;
    ui.form_loaded = FALSE;
    for (size_t i = 0; i < G_N_ELEMENTS(PARAMS); i++) {
        if (strcmp(PARAMS[i].type, d->type) != 0) continue;
        gtk_box_pack_start(GTK_BOX(box), make_label(label_for(d->type, PARAMS[i].key), NULL), FALSE, FALSE, 0);
        GtkWidget *e = gtk_entry_new();
        gtk_entry_set_max_length(GTK_ENTRY(e), 120);
        g_signal_connect(e, "activate", G_CALLBACK(on_save_params), NULL);
        gtk_box_pack_start(GTK_BOX(box), e, FALSE, FALSE, 0);
        GtkWidget *hint = make_label(PARAMS[i].hint, "hint");
        gtk_widget_set_margin_bottom(hint, 6);
        gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
        ui.entries[ui.n_params] = e;
        ui.keys[ui.n_params++] = PARAMS[i].key;
    }
    GtkWidget *save = gtk_button_new_with_label("Lưu thông số");
    add_class(save, "suggested-action");
    g_signal_connect(save, "clicked", G_CALLBACK(on_save_params), NULL);
    gtk_box_pack_start(GTK_BOX(box), save, FALSE, FALSE, 4);

    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(line), TRUE);
    GtkWidget *undo = gtk_button_new_with_label("Bỏ sửa đổi");
    g_signal_connect(undo, "clicked", G_CALLBACK(on_reload_params), NULL);
    GtkWidget *reset = gtk_button_new_with_label("Mặc định");
    g_signal_connect(reset, "clicked", G_CALLBACK(on_reset_params), NULL);
    gtk_box_pack_start(GTK_BOX(line), undo, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(line), reset, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), line, FALSE, FALSE, 0);
    return scrolled(box);
}

/* ===================== Tab nhat ky ===================== */

static void log_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    if (GPOINTER_TO_UINT(data) != ui.log_generation) return;
    ui.log_loading = FALSE;
    if (ui.log_view == NULL || strcmp(id, ui.id) != 0) return;
    if (code != RC_LIST) {
        set_status(FALSE, "%s: %s", id, reply_text(code, msg));
        return;
    }
    char *count = g_strdup_printf("%d dòng", atoi(msg));
    gtk_label_set_text(GTK_LABEL(ui.log_count), count);
    g_free(count);
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui.log_view));
    GtkTextIter a, b;
    gtk_text_buffer_get_bounds(buf, &a, &b);
    char *old = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
    char *text = g_utf8_make_valid(body, -1);
    if (strcmp(old, text) != 0) {
        gtk_text_buffer_set_text(buf, text, -1);
        gtk_text_buffer_get_end_iter(buf, &b);
        gtk_text_buffer_place_cursor(buf, &b);
        gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(ui.log_view), gtk_text_buffer_get_insert(buf));
    }
    g_free(old);
    g_free(text);
}

static void load_log(void){
    CDevice *d = current();
    if (d == NULL || !ui.log_view || ui.log_loading) return;
    ui.log_loading = TRUE;
    device_send(d, "LOG", LOG_LINES, log_reply, GUINT_TO_POINTER(ui.log_generation));
}

static void toggle_auto_log(GtkToggleButton *button, gpointer data){
    (void)data;
    if (gtk_toggle_button_get_active(button)) load_log();
    else {
        // Ignore an outstanding reply so the selection and scroll position stay fixed.
        ui.log_generation++;
        ui.log_loading = FALSE;
    }
}

static GtkWidget *build_log_tab(void){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 8);
    ui.log_auto = gtk_check_button_new_with_label("Tự cập nhật");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui.log_auto), TRUE);
    g_signal_connect(ui.log_auto, "toggled", G_CALLBACK(toggle_auto_log), NULL);
    gtk_box_pack_start(GTK_BOX(bar), ui.log_auto, FALSE, FALSE, 0);
    ui.log_count = make_label("—", "dim-label");
    gtk_box_pack_start(GTK_BOX(bar), ui.log_count, FALSE, FALSE, 0);
    GtkWidget *reload = gtk_button_new_with_label("Tải lại");
    g_signal_connect_swapped(reload, "clicked", G_CALLBACK(load_log), NULL);
    gtk_box_pack_end(GTK_BOX(bar), reload, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    ui.log_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(ui.log_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(ui.log_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(ui.log_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(ui.log_view), 12);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(ui.log_view), 12);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(ui.log_view), 12);
    gtk_text_view_set_pixels_below_lines(GTK_TEXT_VIEW(ui.log_view), 4);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(ui.log_view), TRUE);
    gtk_box_pack_start(GTK_BOX(box), scrolled(ui.log_view), TRUE, TRUE, 0);
    return box;
}

static void on_tab(GtkNotebook *nb, GtkWidget *page, guint num, gpointer data){
    (void)page;
    (void)data;
    if (ui.log_view == NULL) return;    // notebook dang bi huy
    ui.log_visible = (int)num == gtk_notebook_get_n_pages(nb) - 1;
    if (ui.log_visible && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ui.log_auto))) load_log();
}

/* Nhat ky tu cap nhat khi dang mo */
static gboolean log_tick(gpointer data){
    (void)data;
    if (ui.log_visible && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ui.log_auto))) load_log();
    return G_SOURCE_CONTINUE;
}

/* ===================== Dung khung ===================== */

static void add_menu_item(GtkWidget *box, const char *label, void (*fn)(void)){
    GtkWidget *b = gtk_model_button_new();
    g_object_set(b, "text", label, NULL);
    g_signal_connect_swapped(b, "clicked", G_CALLBACK(fn), NULL);
    gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
}

static GtkWidget *build_menu(gboolean connected){
    GtkWidget *button = gtk_menu_button_new();
    gtk_button_set_image(GTK_BUTTON(button), gtk_image_new_from_icon_name("open-menu-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(button, connected ? "Đổi mật khẩu, chuyển vườn hoặc xóa thiết bị"
                                                  : "Chuyển vườn hoặc xóa thiết bị");
    GtkWidget *pop = gtk_popover_new(button);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    if (connected) add_menu_item(box, "Đổi mật khẩu...", dialog_password);
    add_menu_item(box, "Chuyển sang vườn khác...", dialog_move_device);
    add_menu_item(box, "Xóa khỏi vườn...", dialog_remove_device);
    gtk_container_add(GTK_CONTAINER(pop), box);
    gtk_widget_show_all(box);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(button), pop);
    return button;
}

GtkWidget *detail_create(void){
    ui.root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(ui.root, 360, -1);
    add_class(ui.root, "detail");
    g_timeout_add(2000, log_tick, NULL);
    return ui.root;
}

void detail_rebuild(void){
    CDevice *d = store_find_device(app.device);
    gboolean connected = d && d->token[0];
    // Giu nguyen noi dung dang go neu van la thiet bi do va trang thai ket noi khong doi
    GList *children = gtk_container_get_children(GTK_CONTAINER(ui.root));
    gboolean same = children && d && strcmp(ui.id, d->id) == 0 && ui.connected == connected;
    if (same) {
        g_list_free(children);
        detail_refresh();
        return;
    }
    ui.log_generation++;
    ui.log_loading = ui.log_visible = FALSE;
    ui.log_view = ui.info_grid = ui.amount = ui.password = ui.connect_button = NULL;
    ui.n_info = ui.n_params = 0;
    g_list_free_full(children, (GDestroyNotify)gtk_widget_destroy);
    g_strlcpy(ui.id, d ? d->id : "", sizeof(ui.id));
    ui.connected = connected;

    if (d == NULL) {
        GtkWidget *l = make_label("Chọn một thiết bị để xem chi tiết", "dim-label");
        gtk_label_set_xalign(GTK_LABEL(l), 0.5);
        gtk_box_pack_start(GTK_BOX(ui.root), l, TRUE, TRUE, 0);
        gtk_widget_show_all(ui.root);
        return;
    }

    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(head), 16);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_box_pack_start(GTK_BOX(names), make_label(d->id, "heading"), FALSE, FALSE, 0);
    char *sub = g_strdup_printf("%s · %s:%d", type_name(d->type), d->ip, d->port);
    gtk_box_pack_start(GTK_BOX(names), make_label(sub, "dim-label"), FALSE, FALSE, 0);
    g_free(sub);
    gtk_box_pack_start(GTK_BOX(head), names, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(head), build_menu(connected), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ui.root), head, FALSE, FALSE, 0);

    if (!connected) {
        gtk_box_pack_start(GTK_BOX(ui.root), build_connect_page(), TRUE, TRUE, 0);
    } else {
        GtkWidget *nb = gtk_notebook_new();
        gtk_notebook_append_page(GTK_NOTEBOOK(nb), build_info_tab(), gtk_label_new("Thông tin"));
        gtk_notebook_append_page(GTK_NOTEBOOK(nb), build_run_tab(d), gtk_label_new("Điều khiển"));
        gtk_notebook_append_page(GTK_NOTEBOOK(nb), build_params_tab(d), gtk_label_new("Thông số"));
        gtk_notebook_append_page(GTK_NOTEBOOK(nb), build_log_tab(), gtk_label_new("Nhật ký"));
        g_signal_connect(nb, "switch-page", G_CALLBACK(on_tab), NULL);
        gtk_box_pack_start(GTK_BOX(ui.root), nb, TRUE, TRUE, 0);
    }
    gtk_widget_show_all(ui.root);
    detail_refresh();
}

void detail_refresh(void){
    CDevice *d = current();
    if (d == NULL || !ui.connected) return;
    refresh_info(d);
    if (!ui.form_loaded) load_form();
}
