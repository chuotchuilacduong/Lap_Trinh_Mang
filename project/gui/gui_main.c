/*
 * Giao dien do hoa (GTK 3) cho chuong trinh dieu khien vuon cay.
 * Dung chung giao thuc, App ID va du lieu vuon voi controller dong lenh.
 */
#include "gui.h"

#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define POLL_INTERVAL_MS 2000

App app = { .data_dir = "data", .bcast = "255.255.255.255", .scan_port = DEFAULT_SCAN_PORT };

static char store_file[256];

/* Cac chi so tong hop cua vuon */
typedef struct {
    const char *title;
    const char *type, *key;     // nguon so lieu chinh
    gboolean sum;               // cong don moi thiet bi, hay lay gia tri hien tai
} Metric;

static const Metric METRICS[] = {
    { "Độ ẩm đất (%)", TYPE_PUMP, "humidity", FALSE },
    { "Đạm N (mg/kg)", TYPE_FERTILIZER, "n", FALSE },
    { "Lân P (mg/kg)", TYPE_FERTILIZER, "p", FALSE },
    { "Kali K (mg/kg)", TYPE_FERTILIZER, "k", FALSE },
    { "Nước đã tưới (lít)", TYPE_PUMP, "total_water", TRUE },
    { "Phân đã bón (g)", TYPE_FERTILIZER, "total_fert", TRUE },
    { "Điện năng (Wh)", TYPE_LIGHT, "energy_wh", TRUE },
};

typedef struct {
    char id[32];
    GtkWidget *summary, *state, *power;
} DeviceRow;

static struct {
    GtkWidget *gardens, *edit, *remove;
    GtkWidget *stack;                       // "empty" khi chua co vuon
    GtkWidget *title, *location, *clock;
    GtkWidget *power_on, *power_off;
    GtkWidget *values[G_N_ELEMENTS(METRICS)], *notes[G_N_ELEMENTS(METRICS)];
    GtkWidget *devices, *connections, *search, *placeholder;
    DeviceRow rows[MAX_CDEVICES];
    int n_rows;
    GtkWidget *status;
    gboolean updating;                      // dang tu doi widget, bo qua tin hieu
} ui;

/* ===================== Ham dung chung ===================== */

void add_class(GtkWidget *w, const char *css_class){
    gtk_style_context_add_class(gtk_widget_get_style_context(w), css_class);
}

GtkWidget *make_label(const char *text, const char *css_class){
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    if (css_class) add_class(l, css_class);
    return l;
}

const char *type_name(const char *type){
    if (strcmp(type, TYPE_SENSOR) == 0) return "Cảm biến";
    if (strcmp(type, TYPE_PUMP) == 0) return "Bơm tưới";
    if (strcmp(type, TYPE_FERTILIZER) == 0) return "Bón phân";
    if (strcmp(type, TYPE_LIGHT) == 0) return "Đèn quang hợp";
    return type;
}

const char *type_icon(const char *type){
    if (strcmp(type, TYPE_SENSOR) == 0) return "power-profile-performance-symbolic";
    if (strcmp(type, TYPE_PUMP) == 0) return "weather-showers-symbolic";
    if (strcmp(type, TYPE_FERTILIZER) == 0) return "emoji-nature-symbolic";
    return "weather-clear-symbolic";
}

void set_status(gboolean ok, const char *fmt, ...){
    va_list ap;
    va_start(ap, fmt);
    char *text = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    GtkStyleContext *c = gtk_widget_get_style_context(ui.status);
    if (ok) gtk_style_context_remove_class(c, "error");
    else gtk_style_context_add_class(c, "error");
    gtk_label_set_text(GTK_LABEL(ui.status), text);
    g_free(text);
}

/* ===================== Luu du lieu ===================== */

gboolean store_begin(void){
    if (store_load(store_file) == 0 || errno == ENOENT) return TRUE;
    set_status(FALSE, "Không đọc được danh sách vườn: %s", g_strerror(errno));
    return FALSE;
}

gboolean store_commit(void){
    if (store_save() == 0) return TRUE;
    int err = errno;
    store_begin();      // bo thay doi chua luu, bo nho luon khop voi file
    if (err == ESTALE || err == EWOULDBLOCK)
        set_status(FALSE, "Chưa lưu: ứng dụng khác vừa ghi dữ liệu, hãy thử lại");
    else
        set_status(FALSE, "Không lưu được dữ liệu: %s", g_strerror(err));
    return FALSE;
}

/* ===================== Tong hop so lieu vuon ===================== */

static gboolean read_number(const char *id, const char *key, double *out){
    const char *v = live_value(id, key);
    if (v == NULL) return FALSE;
    char *end;
    double x = g_ascii_strtod(v, &end);
    if (end == v || *end || !isfinite(x) || x < 0) return FALSE;
    *out = x;
    return TRUE;
}

static void refresh_metric(int m){
    const Metric *mt = &METRICS[m];
    double total = 0, x;
    int expected = 0, got = 0;
    const char *source = NULL;
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, app.garden) != 0) continue;
        gboolean live = d->token[0] && live_get(d->id)->state == LIVE_ONLINE;
        if (strcmp(d->type, mt->type) == 0) {
            expected++;
            if (!live || !read_number(d->id, mt->key, &x)) continue;
            total = mt->sum ? total + x : x;
            got++;
            source = d->id;
        } else if (!mt->sum && got == 0 && strcmp(d->type, TYPE_SENSOR) == 0 && live &&
                   read_number(d->id, mt->key, &x)) {
            total = x;      // khong co bom/bo bon phan thi dung lan do gan nhat cua cam bien
            source = d->id;
        }
    }
    char value[64], note[64];
    if (source) g_snprintf(value, sizeof(value), "%.1f", total);
    else g_snprintf(value, sizeof(value), "—");
    if (mt->sum) {
        if (expected == 0) g_snprintf(note, sizeof(note), "không có thiết bị");
        else g_snprintf(note, sizeof(note), "%d/%d thiết bị", got, expected);
    } else {
        g_snprintf(note, sizeof(note), "%s", source ? source : "chưa có số liệu");
    }
    gtk_label_set_text(GTK_LABEL(ui.values[m]), value);
    gtk_label_set_text(GTK_LABEL(ui.notes[m]), note);
}

/* ===================== Danh sach thiet bi ===================== */

static const char *val(const char *id, const char *key){
    const char *v = live_value(id, key);
    return v ? v : "?";
}

static char *device_summary(const CDevice *d){
    const char *id = d->id;
    if (strcmp(d->type, TYPE_SENSOR) == 0) {
        if (live_value(id, "humidity") == NULL) return g_strdup("Chưa có lần đo nào");
        return g_strdup_printf("Ẩm %s%% · N %s · P %s · K %s", val(id, "humidity"), val(id, "n"), val(id, "p"),
                               val(id, "k"));
    }
    if (strcmp(d->type, TYPE_PUMP) == 0)
        return g_strdup_printf("Ngưỡng ẩm %s–%s%% · đã tưới %s lít", val(id, "hmin"), val(id, "hmax"),
                               val(id, "total_water"));
    if (strcmp(d->type, TYPE_FERTILIZER) == 0)
        return g_strdup_printf("Ngưỡng N/P/K %s/%s/%s · đã bón %s g", val(id, "nmin"), val(id, "pmin"),
                               val(id, "kmin"), val(id, "total_fert"));
    if (strcmp(d->type, TYPE_LIGHT) == 0)
        return g_strdup_printf("Đèn đang %s · %s W · %s Wh",
                               strcmp(val(id, "light"), "ON") == 0 ? "sáng" : "tắt", val(id, "watt"),
                               val(id, "energy_wh"));
    return g_strdup("");
}

static void refresh_row(DeviceRow *r){
    CDevice *d = store_find_device(r->id);
    if (d == NULL) return;
    Live *l = live_get(d->id);
    gboolean online = d->token[0] && l->state == LIVE_ONLINE;
    const char *state = !d->token[0] ? "Chưa kết nối" : online ? "Trực tuyến"
                        : l->state == LIVE_OFFLINE ? "Mất liên lạc" : "Đang đọc...";
    gtk_label_set_text(GTK_LABEL(r->state), state);
    GtkStyleContext *c = gtk_widget_get_style_context(r->state);
    gtk_style_context_remove_class(c, "online");
    gtk_style_context_remove_class(c, "offline");
    if (online) gtk_style_context_add_class(c, "online");
    else if (d->token[0] && l->state == LIVE_OFFLINE) gtk_style_context_add_class(c, "offline");

    char *text = online ? device_summary(d) : g_strdup_printf("%s:%d", d->ip, d->port);
    gtk_label_set_text(GTK_LABEL(r->summary), text);
    g_free(text);

    gtk_widget_set_sensitive(r->power, online && l->commands == 0);
    if (l->commands == 0) {
        gboolean on = online && strcmp(val(d->id, "power"), "ON") == 0;
        ui.updating = TRUE;
        gtk_switch_set_active(GTK_SWITCH(r->power), on);
        gtk_switch_set_state(GTK_SWITCH(r->power), on);
        ui.updating = FALSE;
    }
}

static void power_reply(const char *id, int code, const char *msg, const char *body, gpointer data){
    (void)body;
    if (code == RC_OK) set_status(TRUE, "%s: Đã %s", id, data ? "bật" : "tắt");
    else set_status(FALSE, "%s: %s", id, reply_text(code, msg));
}

/* Nut gat chi doi trang thai that khi thiet bi xac nhan (o lan INFO sau) */
static gboolean on_power(GtkSwitch *sw, gboolean on, gpointer data){
    (void)sw;
    if (ui.updating) return FALSE;
    const DeviceRow *r = data;
    CDevice *d = store_find_device(r->id);
    if (d) {
        device_send(d, "POWER", on ? "ON" : "OFF", power_reply, GINT_TO_POINTER(on));
        gtk_widget_set_sensitive(r->power, FALSE);
    }
    return TRUE;
}

static GtkWidget *build_device_row(const CDevice *d, DeviceRow *r){
    g_strlcpy(r->id, d->id, sizeof(r->id));
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_container_set_border_width(GTK_CONTAINER(box), 12);
    GtkWidget *icon = gtk_image_new_from_icon_name(type_icon(d->type), GTK_ICON_SIZE_LARGE_TOOLBAR);
    add_class(icon, "device-icon");
    gtk_box_pack_start(GTK_BOX(box), icon, FALSE, FALSE, 0);

    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(line), make_label(type_name(d->type), "value"), FALSE, FALSE, 0);
    GtkWidget *id = make_label(d->id, "dim-label");
    gtk_label_set_ellipsize(GTK_LABEL(id), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_tooltip_text(id, d->id);
    gtk_box_pack_start(GTK_BOX(line), id, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(text), line, FALSE, FALSE, 0);
    r->summary = make_label("", "dim-label");
    gtk_label_set_ellipsize(GTK_LABEL(r->summary), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(text), r->summary, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), text, TRUE, TRUE, 0);

    r->state = make_label("", "state");
    gtk_widget_set_valign(r->state, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(box), r->state, FALSE, FALSE, 0);
    r->power = gtk_switch_new();
    gtk_widget_set_valign(r->power, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(r->power, "Bật / tắt thiết bị");
    g_signal_connect(r->power, "state-set", G_CALLBACK(on_power), r);
    gtk_box_pack_start(GTK_BOX(box), r->power, FALSE, FALSE, 0);
    return box;
}

/* ===================== Dung lai / cap nhat ===================== */

static void clear_list(GtkWidget *list){
    g_list_free_full(gtk_container_get_children(GTK_CONTAINER(list)), (GDestroyNotify)gtk_widget_destroy);
}

static void rebuild_gardens(void){
    clear_list(ui.gardens);
    if (store_find_garden(app.garden) == NULL)
        g_strlcpy(app.garden, g_ngardens ? g_gardens[0].name : "", sizeof(app.garden));
    for (int i = 0; i < g_ngardens; i++) {
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_container_set_border_width(GTK_CONTAINER(box), 10);
        GtkWidget *name = make_label(g_gardens[i].name, "value");
        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
        gtk_box_pack_start(GTK_BOX(box), name, FALSE, FALSE, 0);
        char *sub = g_strdup_printf("%d thiết bị", store_count_devices(g_gardens[i].name));
        gtk_box_pack_start(GTK_BOX(box), make_label(sub, "dim-label"), FALSE, FALSE, 0);
        g_free(sub);
        gtk_list_box_insert(GTK_LIST_BOX(ui.gardens), box, -1);
        if (strcmp(g_gardens[i].name, app.garden) == 0)
            gtk_list_box_select_row(GTK_LIST_BOX(ui.gardens),
                                    gtk_list_box_get_row_at_index(GTK_LIST_BOX(ui.gardens), i));
    }
    gtk_widget_show_all(ui.gardens);
}

static gboolean matches_device(GtkListBoxRow *row, gpointer data){
    (void)data;
    const char *query = gtk_entry_get_text(GTK_ENTRY(ui.search));
    if (!*query) return TRUE;
    GtkWidget *child = gtk_bin_get_child(GTK_BIN(row));
    const char *terms = g_object_get_data(G_OBJECT(child), "terms");
    char *folded = g_utf8_casefold(query, -1);
    gboolean match = strstr(terms, g_strstrip(folded)) != NULL;
    g_free(folded);
    return match;
}

static void filter_devices(void){
    GtkListBox *list = GTK_LIST_BOX(ui.devices);
    gtk_label_set_text(GTK_LABEL(ui.placeholder), ui.n_rows
        ? "Không tìm thấy thiết bị phù hợp."
        : "Vườn chưa có thiết bị. Bấm \"Quét thiết bị\" để thêm.");
    gtk_list_box_invalidate_filter(list);
    GtkListBoxRow *selected = gtk_list_box_get_selected_row(list);
    if (selected && gtk_widget_get_child_visible(GTK_WIDGET(selected))) return;

    GtkListBoxRow *first = NULL;
    for (int i = 0; i < ui.n_rows; i++) {
        GtkListBoxRow *row = gtk_list_box_get_row_at_index(list, i);
        if (gtk_widget_get_child_visible(GTK_WIDGET(row))) {
            first = row;
            break;
        }
    }
    gtk_list_box_select_row(list, first);
    g_strlcpy(app.device, first ? ui.rows[gtk_list_box_row_get_index(first)].id : "", sizeof(app.device));
    if (!ui.updating) detail_rebuild();
}

static void rebuild_devices(void){
    clear_list(ui.devices);
    ui.n_rows = 0;
    CDevice *sel = store_find_device(app.device);
    if (sel == NULL || strcmp(sel->garden, app.garden) != 0) app.device[0] = '\0';
    for (int i = 0; i < g_ndevices; i++) {
        CDevice *d = &g_devices[i];
        if (strcmp(d->garden, app.garden) != 0) continue;
        if (!app.device[0]) g_strlcpy(app.device, d->id, sizeof(app.device));
        int k = ui.n_rows++;
        GtkWidget *child = build_device_row(d, &ui.rows[k]);
        char *terms = g_strdup_printf("%s %s %s %s", d->id, type_name(d->type), d->type, d->ip);
        g_object_set_data_full(G_OBJECT(child), "terms", g_utf8_casefold(terms, -1), g_free);
        g_free(terms);
        gtk_list_box_insert(GTK_LIST_BOX(ui.devices), child, -1);
        if (strcmp(d->id, app.device) == 0)
            gtk_list_box_select_row(GTK_LIST_BOX(ui.devices),
                                    gtk_list_box_get_row_at_index(GTK_LIST_BOX(ui.devices), k));
    }
    gtk_widget_show_all(ui.devices);
    filter_devices();
}

void ui_refresh(void){
    int online = 0, offline = 0, pending = 0;
    const char *day = NULL, *time = NULL;
    for (int i = 0; i < ui.n_rows; i++) {
        refresh_row(&ui.rows[i]);
        CDevice *d = store_find_device(ui.rows[i].id);
        if (!d || !d->token[0]) continue;
        Live *live = live_get(d->id);
        if (live->state == LIVE_OFFLINE) offline++;
        else if (live->state != LIVE_ONLINE) pending++;
        else online++;
        if (day == NULL && live->state == LIVE_ONLINE) {
            day = live_value(d->id, "day");
            time = live_value(d->id, "time");
        }
    }
    char *summary = g_strdup_printf("%d/%d trực tuyến", online, ui.n_rows);
    char *details = g_strdup_printf("%d mất liên lạc · %d đang đọc · %d chưa kết nối",
                                    offline, pending, ui.n_rows - online - offline - pending);
    gtk_label_set_text(GTK_LABEL(ui.connections), summary);
    gtk_widget_set_tooltip_text(ui.connections, details);
    g_free(details);
    g_free(summary);

    char *clock = day && time ? g_strdup_printf("Ngày %s, %s (mô phỏng)", day, time) : g_strdup("");
    gtk_label_set_text(GTK_LABEL(ui.clock), clock);
    gtk_widget_set_visible(ui.clock, *clock != '\0');
    g_free(clock);
    for (size_t i = 0; i < G_N_ELEMENTS(METRICS); i++) refresh_metric(i);
    detail_refresh();
}

/* Hien noi dung vuon dang chon, khong dung toi danh sach vuon ben trai */
static void show_garden(void){
    ui.updating = TRUE;
    rebuild_devices();
    ui.updating = FALSE;

    Garden *g = store_find_garden(app.garden);
    gtk_widget_set_sensitive(ui.edit, g != NULL);
    gtk_widget_set_sensitive(ui.remove, g != NULL);
    gtk_widget_set_sensitive(ui.power_on, ui.n_rows > 0);
    gtk_widget_set_sensitive(ui.power_off, ui.n_rows > 0);
    gtk_label_set_text(GTK_LABEL(ui.title), g ? g->name : "");
    gtk_label_set_text(GTK_LABEL(ui.location), g ? g->location : "");
    gtk_widget_set_visible(ui.location, g && g->location[0]);
    gtk_stack_set_visible_child_name(GTK_STACK(ui.stack), g ? "garden" : "empty");
    detail_rebuild();
    ui_refresh();
}

void ui_rebuild(void){
    ui.updating = TRUE;
    rebuild_gardens();
    ui.updating = FALSE;
    show_garden();
}

static void on_garden_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data){
    (void)list;
    (void)data;
    if (ui.updating || row == NULL) return;
    gtk_entry_set_text(GTK_ENTRY(ui.search), "");
    g_strlcpy(app.garden, g_gardens[gtk_list_box_row_get_index(row)].name, sizeof(app.garden));
    show_garden();      // khong goi ui_rebuild: hang dang duoc bam se bi huy giua chung
    poll_garden();
}

static void on_device_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data){
    (void)list;
    (void)data;
    if (ui.updating || row == NULL) return;
    g_strlcpy(app.device, ui.rows[gtk_list_box_row_get_index(row)].id, sizeof(app.device));
    detail_rebuild();
}

static gboolean on_poll(gpointer data){
    (void)data;
    poll_garden();
    return G_SOURCE_CONTINUE;
}

/* ===================== Dung cua so ===================== */

static void on_add_garden(void){ dialog_garden(FALSE); }
static void on_edit_garden(void){ dialog_garden(TRUE); }
static void on_power_on(void){ dialog_power_all(TRUE); }
static void on_power_off(void){ dialog_power_all(FALSE); }

static GtkWidget *icon_button(const char *icon, const char *tip, void (*fn)(void)){
    GtkWidget *b = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text(b, tip);
    g_signal_connect_swapped(b, "clicked", G_CALLBACK(fn), NULL);
    return b;
}

static GtkWidget *text_button(const char *text, void (*fn)(void)){
    GtkWidget *b = gtk_button_new_with_label(text);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    g_signal_connect_swapped(b, "clicked", G_CALLBACK(fn), NULL);
    return b;
}

static GtkWidget *build_sidebar(void){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(box, 200, -1);
    add_class(box, "sidebar");
    ui.gardens = gtk_list_box_new();
    g_signal_connect(ui.gardens, "row-selected", G_CALLBACK(on_garden_selected), NULL);
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), ui.gardens);
    gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 0);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(bar), 8);
    ui.edit = icon_button("document-edit-symbolic", "Sửa tên / vị trí vườn", on_edit_garden);
    ui.remove = icon_button("user-trash-symbolic", "Xóa vườn", dialog_remove_garden);
    gtk_box_pack_start(GTK_BOX(bar), icon_button("list-add-symbolic", "Tạo vườn mới", on_add_garden), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), ui.edit, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), ui.remove, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    return box;
}

static GtkWidget *build_garden_page(void){
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_container_set_border_width(GTK_CONTAINER(page), 20);

    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *names = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    ui.title = make_label("", "title-text");
    ui.location = make_label("", "dim-label");
    ui.clock = make_label("", "dim-label");
    gtk_label_set_ellipsize(GTK_LABEL(ui.title), PANGO_ELLIPSIZE_END);
    gtk_label_set_ellipsize(GTK_LABEL(ui.location), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(names), ui.title, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(names), ui.location, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(names), ui.clock, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(head), names, TRUE, TRUE, 0);
    ui.power_on = text_button("Bật tất cả", on_power_on);
    ui.power_off = text_button("Tắt tất cả", on_power_off);
    gtk_box_pack_start(GTK_BOX(head), ui.power_on, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(head), ui.power_off, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), head, FALSE, FALSE, 0);

    // hang 1: trang thai dat (4 o), hang 2: tai nguyen da dung (3 o)
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    for (int i = 0; i < (int)G_N_ELEMENTS(METRICS); i++) {
        GtkWidget *tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        add_class(tile, "tile");
        add_class(tile, i < 4 ? "soil" : "usage");
        gtk_widget_set_tooltip_text(tile, METRICS[i].title);
        ui.values[i] = make_label("—", "metric");
        ui.notes[i] = make_label("", "hint");
        GtkWidget *title = make_label(METRICS[i].title, "dim-label");
        gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
        gtk_label_set_ellipsize(GTK_LABEL(ui.values[i]), PANGO_ELLIPSIZE_END);
        gtk_label_set_ellipsize(GTK_LABEL(ui.notes[i]), PANGO_ELLIPSIZE_END);
        gtk_box_pack_start(GTK_BOX(tile), title, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(tile), ui.values[i], FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(tile), ui.notes[i], FALSE, FALSE, 0);
        if (i < 4) gtk_grid_attach(GTK_GRID(grid), tile, i * 3, 0, 3, 1);
        else gtk_grid_attach(GTK_GRID(grid), tile, (i - 4) * 4, 1, 4, 1);
    }
    gtk_box_pack_start(GTK_BOX(page), grid, FALSE, FALSE, 0);

    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_pack_start(GTK_BOX(toolbar), make_label("Thiết bị", "heading"), FALSE, FALSE, 0);
    ui.connections = make_label("", "dim-label");
    gtk_box_pack_start(GTK_BOX(toolbar), ui.connections, FALSE, FALSE, 0);
    ui.search = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ui.search), "Tìm ID, loại hoặc IP");
    gtk_entry_set_width_chars(GTK_ENTRY(ui.search), 16);
    gtk_box_pack_end(GTK_BOX(toolbar), ui.search, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), toolbar, FALSE, FALSE, 0);

    ui.devices = gtk_list_box_new();
    add_class(ui.devices, "devices");
    g_signal_connect(ui.devices, "row-selected", G_CALLBACK(on_device_selected), NULL);
    ui.placeholder = make_label("", "dim-label");
    gtk_label_set_xalign(GTK_LABEL(ui.placeholder), 0.5);
    gtk_widget_set_margin_top(ui.placeholder, 40);
    gtk_widget_set_margin_bottom(ui.placeholder, 40);
    gtk_widget_show(ui.placeholder);
    gtk_list_box_set_placeholder(GTK_LIST_BOX(ui.devices), ui.placeholder);
    gtk_list_box_set_filter_func(GTK_LIST_BOX(ui.devices), matches_device, NULL, NULL);
    g_signal_connect_swapped(ui.search, "changed", G_CALLBACK(filter_devices), NULL);
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), ui.devices);
    gtk_box_pack_start(GTK_BOX(page), sw, TRUE, TRUE, 0);

    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(row), page, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), detail_create(), FALSE, FALSE, 0);
    return row;
}

static GtkWidget *build_empty_page(void){
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    GtkWidget *l = make_label("Chưa có vườn nào", "title-text");
    gtk_label_set_xalign(GTK_LABEL(l), 0.5);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), make_label("Quét để tìm thiết bị và đưa vào vườn đầu tiên.", "dim-label"),
                       FALSE, FALSE, 0);
    GtkWidget *b = text_button("Quét thiết bị", dialog_scan);
    add_class(b, "suggested-action");
    gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
    return box;
}

static void load_css(void){
    static const char css[] =
        ".sidebar { background: @theme_base_color; border-right: 1px solid @borders; }"
        ".detail { background: @theme_base_color; border-left: 1px solid @borders; }"
        ".title-text { font-size: 20px; font-weight: bold; }"
        ".heading { font-size: 16px; font-weight: bold; }"
        ".value { font-weight: bold; }"
        ".metric { font-size: 19px; font-weight: bold; }"
        ".hint { font-size: 12px; opacity: 0.8; }"
        ".tile { padding: 10px 12px; border: 1px solid @borders; border-radius: 8px; background: @theme_base_color; }"
        ".tile.soil { border-top: 3px solid #339978; }"
        ".tile.usage { border-top: 3px solid #508bc4; }"
        ".devices { border: 1px solid @borders; border-radius: 8px; }"
        ".devices row { border-bottom: 1px solid alpha(@borders, 0.6); }"
        ".devices row:hover { background-color: alpha(@theme_selected_bg_color, 0.09); }"
        ".devices row:selected { background-color: @theme_selected_bg_color; color: @theme_selected_fg_color; }"
        ".state { font-size: 12px; padding: 4px 8px; border-radius: 12px; background: alpha(currentColor, 0.09); }"
        ".state.online { color: mix(@theme_fg_color, #219764, 0.65); opacity: 1; }"
        ".state.offline { color: @error_color; opacity: 1; }"
        ".devices row:selected .state { color: @theme_selected_fg_color; }"
        ".statusbar { padding: 7px 12px; border-top: 1px solid @borders; }"
        "label.error { color: @error_color; }";
    GtkCssProvider *p = gtk_css_provider_new();
    gtk_css_provider_load_from_data(p, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(p),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(p);
}

static void build_window(void){
    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(app.window), 1180, 720);
    g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *bar = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(bar), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(bar), "Điều khiển vườn cây tự động");
    gtk_header_bar_set_subtitle(GTK_HEADER_BAR(bar), app.app_id);
    GtkWidget *scan = text_button("Quét thiết bị", dialog_scan);
    add_class(scan, "suggested-action");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(bar), scan);
    gtk_window_set_titlebar(GTK_WINDOW(app.window), bar);

    GtkWidget *body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(body), build_sidebar(), FALSE, FALSE, 0);
    ui.stack = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(ui.stack), build_garden_page(), "garden");
    gtk_stack_add_named(GTK_STACK(ui.stack), build_empty_page(), "empty");
    gtk_box_pack_start(GTK_BOX(body), ui.stack, TRUE, TRUE, 0);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(root), body, TRUE, TRUE, 0);
    ui.status = make_label("Sẵn sàng", "statusbar");
    gtk_label_set_ellipsize(GTK_LABEL(ui.status), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(root), ui.status, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(app.window), root);
    gtk_widget_show_all(app.window);
}

int main(int argc, char *argv[]){
    gtk_init(&argc, &argv);
    // giao thuc dung dau cham thap phan, khong phu thuoc ngon ngu he thong
    setlocale(LC_NUMERIC, "C");

    for (int i = 1; i < argc; i += 2) {
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (value && strcmp(argv[i], "-b") == 0) g_strlcpy(app.bcast, value, sizeof(app.bcast));
        else if (value && strcmp(argv[i], "-p") == 0) app.scan_port = atoi(value);
        else if (value && strcmp(argv[i], "-d") == 0) g_strlcpy(app.data_dir, value, sizeof(app.data_dir));
        else {
            g_printerr("Cach dung: %s [-b dia_chi_broadcast] [-p cong_quet] [-d thu_muc_du_lieu]\n", argv[0]);
            return 1;
        }
    }
    if ((mkdir(app.data_dir, 0755) < 0 && errno != EEXIST) ||
        app_id_load(app.data_dir, app.app_id, sizeof(app.app_id)) < 0) {
        g_printerr("Khong khoi tao duoc App ID: %s\n", g_strerror(errno));
        return 1;
    }
    g_snprintf(store_file, sizeof(store_file), "%s/gardens.txt", app.data_dir);
    if (store_load(store_file) < 0 && errno != ENOENT) {
        g_printerr("Khong doc duoc danh sach vuon: %s\n", g_strerror(errno));
        return 1;
    }

    load_css();
    build_window();
    ui_rebuild();
    poll_garden();
    g_timeout_add(POLL_INTERVAL_MS, on_poll, NULL);
    gtk_main();
    return 0;
}
