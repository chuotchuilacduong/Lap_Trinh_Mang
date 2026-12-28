#ifndef DEVICE_CLIENT_H
#define DEVICE_CLIENT_H

#include <stddef.h>
#include "net.h"

/*
 * Phan giao tiep voi thiet bi dung chung cho controller dong lenh va giao dien do hoa.
 * Cac ham o day khong in ra man hinh va khong dung bien toan cuc, nen goi duoc tu luong phu.
 */

#define MAX_KV 32
#define SCAN_TIMEOUT_MS 2000
#define MAX_FOUND 64

typedef struct {
    char key[32];
    char val[128];
} KV;

typedef struct {
    int fd;
    StreamBuf sb;
} Link;

/* Thiet bi tra loi goi tin quet */
typedef struct {
    char id[32], type[16], ip[64], power[8];
    int port;
    char garden[32];      // ten vuon do server khai bao, rong neu khong co
} Found;

int link_connect(Link *l, const char *ip, int port);
void link_close(Link *l);
/* Gui 1 lenh, doc dong trang thai. Tra ve ma phan hoi (-1 neu mat ket noi), msg = phan noi dung sau ma */
int link_request(Link *l, char *msg, size_t sz, const char *cmd);
/* Doc 1 dong tiep theo cua phan hoi nhieu dong. Tra ve 1 neu co dong */
int link_read_line(Link *l, char *line, size_t sz);

/* Tach "key=value key=value ..." (sua truc tiep chuoi s). Tra ve so cap */
int parse_kv(char *s, KV *kv, int max);
const char *kv_get(const KV *kv, int n, const char *key);

/* Gui goi tin SCAN. Tra ve socket de doc phan hoi, -1 neu loi (xem errno) */
int scan_open(const char *bcast, int port, const char *app_id);
/* Doc phan hoi trong timeout_ms roi dong socket. Tra ve so thiet bi (bo phan hoi lap lai) */
int scan_collect(int fd, Found *found, int max, int timeout_ms);
/*
 * Thiet bi da luu trong vuon `garden` nay tra loi tu dia chi khac: co nen tu cap nhat dia chi khong?
 * 0 neu co ve la thiet bi khac trung ID: vuon tren server khac ten, hoac nhieu may cung tra loi ID nay.
 */
int scan_same_device(const Found *found, int n, int i, const char *garden);

/* Doc App ID tu <dir>/app_id, tao moi neu chua co. Tra ve 0 neu thanh cong */
int app_id_load(const char *dir, char *id, size_t sz);

#endif
