#ifndef GUI_H
#define GUI_H

#include <gtk/gtk.h>

#include "device_client.h"
#include "garden_store.h"
#include "protocol.h"

/* ===================== Trang thai dung chung (chi dung o luong giao dien) ===================== */

typedef struct {
    char app_id[32];
    char data_dir[200];
    char bcast[64];
    int scan_port;
    GtkWidget *window;
    char garden[32];        // vuon dang chon, rong neu chua co
    char device[32];        // ID thiet bi dang chon, rong neu chua chon
} App;

extern App app;

/* ===================== Du lieu moi nhat doc tu thiet bi (gui_task.c) ===================== */

typedef enum { LIVE_WAITING, LIVE_ONLINE, LIVE_OFFLINE } LiveState;

typedef struct {
    LiveState state;
    KV kv[MAX_KV];
    int n;
    gboolean polling;       // dang cho phan hoi INFO
    int commands;           // so lenh dieu khien dang cho phan hoi
    unsigned version;       // tang sau moi lenh, de bo phan hoi INFO da cu
} Live;

/* Khong bao gio NULL, con tro on dinh suot chuong trinh */
Live *live_get(const char *id);
/* Gia tri cua 1 khoa trong INFO, NULL neu chua co */
const char *live_value(const char *id, const char *key);

/* ===================== Goi thiet bi o luong phu (gui_task.c) ===================== */

#define CODE_NO_REPLY  -1
#define CODE_WRONG_DEV -2
#define CODE_NOT_SAVED -3

/* Goi o luong giao dien khi co ket qua. body = cac dong log (chi voi lenh LOG), nguoc lai la NULL */
typedef void (*ReplyFn)(const char *id, int code, const char *msg, const char *body, gpointer data);

/* Gui "<verb> <token> [args]" toi thiet bi. fn co the NULL */
void device_send(const CDevice *d, const char *verb, const char *args, ReplyFn fn, gpointer data);
void device_connect(const CDevice *d, const char *password, ReplyFn fn, gpointer data);
/* Doc INFO cua moi thiet bi da xac thuc trong vuon dang chon */
void poll_garden(void);
/* Thong bao loi de hien cho nguoi dung */
const char *reply_text(int code, const char *msg);

/* ===================== Luu du lieu (gui_main.c) ===================== */

/*
 * Moi thay doi deu theo trinh tu: store_begin() doc lai file, sua, store_commit().
 * Nho vay giao dien khong ghi de thay doi cua controller khac dung chung thu muc du lieu.
 * Sau store_begin() moi con tro Garden/CDevice cu deu het hieu luc.
 */
gboolean store_begin(void);
gboolean store_commit(void);

void set_status(gboolean ok, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
/* Dung lai danh sach vuon, thiet bi va khung chi tiet */
void ui_rebuild(void);
/* Chi cap nhat so lieu tren cac widget dang co */
void ui_refresh(void);

GtkWidget *make_label(const char *text, const char *css_class);
void add_class(GtkWidget *w, const char *css_class);
const char *type_name(const char *type);
const char *type_icon(const char *type);

/* ===================== Khung chi tiet thiet bi (gui_detail.c) ===================== */

GtkWidget *detail_create(void);
void detail_rebuild(void);
void detail_refresh(void);

/* ===================== Hop thoai (gui_dialogs.c) ===================== */

gboolean ask(const char *title, const char *text, const char *yes);
void show_message(GtkMessageType type, const char *title, const char *text);
/* Mat khau va ten vuon: khac rong, vua bo dem, khong co khoang trang hay '|' */
gboolean valid_name(const char *s, size_t cap);
void dialog_garden(gboolean edit);
void dialog_remove_garden(void);
void dialog_scan(void);
void dialog_password(void);
void dialog_move_device(void);
void dialog_remove_device(void);
void dialog_power_all(gboolean on);

#endif
