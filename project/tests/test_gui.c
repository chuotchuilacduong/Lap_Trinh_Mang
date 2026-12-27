/* Exercise the GTK callbacks with a local simulator started by test_gui.py. */
#define main controller_entry
#include "../gui/gui_main.c"
#undef main
#define ui detail
#include "../gui/gui_detail.c"
#undef ui

#define WAIT_FOR(condition) do { \
    gint64 deadline = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND; \
    while (!(condition)) { \
        if (g_get_monotonic_time() > deadline) g_error("Timeout: %s", #condition); \
        g_main_context_iteration(NULL, FALSE); \
        g_usleep(1000); \
    } \
} while (0)

static void wait_idle(void){
    Live *l = live_get(app.device);
    WAIT_FOR(!l->commands && !l->polling);
    g_assert_cmpint(l->state, ==, LIVE_ONLINE);
}

static void check_device(int index){
    GtkListBox *list = GTK_LIST_BOX(ui.devices);
    gtk_list_box_select_row(list, gtk_list_box_get_row_at_index(list, index));
    gtk_entry_set_text(GTK_ENTRY(detail.password), "incorrect");
    gtk_button_clicked(GTK_BUTTON(detail.connect_button));
    WAIT_FOR(detail.connect_button && gtk_widget_get_sensitive(detail.connect_button));
    g_assert_false(current()->token[0]);
    gtk_entry_set_text(GTK_ENTRY(detail.password), "demo123");
    gtk_button_clicked(GTK_BUTTON(detail.connect_button));
    WAIT_FOR(detail.connected && detail.form_loaded);
    g_assert_cmpint(detail.n_info, >, 0);

    for (int on = 0; on <= 1; on++) {
        gtk_switch_set_active(GTK_SWITCH(ui.rows[index].power), on);
        wait_idle();
        g_assert_cmpstr(live_value(app.device, "power"), ==, on ? "ON" : "OFF");
    }
    const char *values[MAX_PARAMS];
    for (int i = 0; i < detail.n_params; i++) {
        const char *key = detail.keys[i];
        values[i] = "22";
        if (!strcmp(key, "hmax")) values[i] = "80";
        if (!strcmp(key, "times"))
            values[i] = !strcmp(current()->type, TYPE_LIGHT) ? "18:00-22:00" : "06:00,17:00";
        gtk_entry_set_text(GTK_ENTRY(detail.entries[i]), values[i]);
    }
    g_signal_emit_by_name(detail.entries[0], "activate");
    wait_idle();
    for (int i = 0; i < detail.n_params; i++)
        g_assert_cmpstr(live_value(app.device, detail.keys[i]), ==, values[i]);
    on_run(NULL, "OK");
    wait_idle();
    g_assert_true(g_str_has_suffix(gtk_label_get_text(GTK_LABEL(ui.status)), ": OK"));
    device_send(current(), "CHPASS", "demo123 changed", report, "CHPASS");
    wait_idle();
    g_assert_true(g_str_has_suffix(gtk_label_get_text(GTK_LABEL(ui.status)), ": CHPASS"));
    device_send(current(), "RESET", NULL, params_reply, "RESET");
    wait_idle();
    g_assert_true(g_str_has_suffix(gtk_label_get_text(GTK_LABEL(ui.status)), ": RESET"));
    load_log();
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(detail.log_auto), FALSE);
    detail.log_visible = TRUE;
    log_tick(NULL);
    g_assert_false(detail.log_loading);
    load_log();
    WAIT_FOR(!detail.log_loading);
    g_assert_cmpint(atoi(gtk_label_get_text(GTK_LABEL(detail.log_count))), >, 0);
    detail.log_visible = FALSE;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(detail.log_view));
    g_assert_cmpint(gtk_text_buffer_get_char_count(buffer), >, 0);
}

int main(int argc, char **argv){
    gtk_init(&argc, &argv);
    setlocale(LC_NUMERIC, "C");
    g_assert_cmpint(argc, ==, 2);
    strcpy(app.app_id, "TEST-GUI");
    strcpy(store_file, "gardens.txt");
    load_css();
    build_window();
    ui_rebuild();
    g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(ui.connections)), ==, "0/0 trực tuyến");
    Found found[MAX_FOUND];
    int n = 0;
    for (int i = 0; i < 4 && n != 4; i++) {
        int fd = scan_open("127.0.0.1", atoi(argv[1]), app.app_id);
        g_assert_cmpint(fd, >=, 0);
        n = scan_collect(fd, found, MAX_FOUND, 500);
    }
    g_assert_cmpint(n, ==, 4);
    g_assert_true(store_begin());
    g_assert_nonnull(store_add_garden("Test", "Local"));
    for (int i = 0; i < n; i++) {
        Found *f = &found[i];
        g_assert_cmpstr(f->ip, ==, "127.0.0.1");
        g_assert_true(g_str_has_prefix(f->id, "TEST-"));
        g_assert_nonnull(store_add_device("Test", f->id, f->type, f->ip, f->port));
    }
    g_assert_true(store_commit());
    ui_rebuild();
    for (int i = 0; i < n; i++) check_device(i);
    g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(ui.connections)), ==, "4/4 trực tuyến");
    gtk_entry_set_text(GTK_ENTRY(ui.search), "bón phân");
    g_assert_cmpstr(app.device, ==, "TEST-fertilizer");
    gtk_entry_set_text(GTK_ENTRY(ui.search), "missing");
    g_assert_null(current());
    gtk_entry_set_text(GTK_ENTRY(ui.search), "test-PUMP");
    g_assert_cmpstr(app.device, ==, "TEST-pump");
    gtk_entry_set_text(GTK_ENTRY(ui.search), "");
    g_assert_cmpstr(app.device, ==, "TEST-pump");
    g_print("GTK: OK\n");
    return 0;
}
