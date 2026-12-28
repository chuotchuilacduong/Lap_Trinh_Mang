/*
 * Unit test cho device/device.c: thong so, luu trang thai, log, mo phong
 * va xu ly tung lenh cua giao thuc (dung socketpair thay cho ket noi TCP).
 */
#include "test.h"
#include "device.h"
#include "device_settings.h"
#include "net.h"

#include <stdarg.h>
#include <sys/stat.h>
#include <sys/socket.h>

static int sv[2];
static StreamBuf rsb;
static char resp[8192];
static int last_ret;

static void reset_world(void){
    g_sim_min = 0;
    g_start_tod = 0;
    g_plots[0].env = (Environment){ 55.0, 35.0, 30.0, 32.0 };
    sb_init(&rsb);
}

/* Gui 1 lenh toi thiet bi, tra ve ma phan hoi (resp chua ca dong) */
static int cmd(Device *d, const char *fmt, ...){
    char line[8192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    last_ret = dev_handle_command(d, sv[0], line, "test-peer");
    if (recv_line(sv[1], &rsb, resp, sizeof(resp), 1000) != 1) {
        resp[0] = '\0';
        return -1;
    }
    return atoi(resp);
}

static void login(Device *d, const char *app, char *token){
    CHECK_INT(cmd(d, "CONNECT %s %s", app, d->password), RC_OK);
    sscanf(resp, "%*d %16s", token);
}

static void make(Device *d, DevType t, const char *id){
    reset_world();
    dev_init(d, t, id, "pw", 9000);
    dev_open_log(d);
}

static int log_has(Device *d, const char *text){
    char path[128], buf[65536];
    snprintf(path, sizeof(path), "logs/%s.log", d->id);
    read_file(path, buf, sizeof(buf));
    return strstr(buf, text) != NULL;
}

/* ===================== Kieu thiet bi, khoi tao, log ===================== */

static void test_type_names(void){
    CHECK_STR(dev_type_name(DEV_SENSOR), "SENSOR");
    CHECK_STR(dev_type_name(DEV_LIGHT), "LIGHT");
    CHECK_INT(dev_type_parse("pump"), DEV_PUMP);
    CHECK_INT(dev_type_parse("FERTILIZER"), DEV_FERTILIZER);
    CHECK_INT(dev_type_parse("fert"), DEV_FERTILIZER);
    CHECK_INT(dev_type_parse("sensor"), DEV_SENSOR);
    CHECK_INT(dev_type_parse("toaster"), -1);
}

static void test_init_defaults_and_log(void){
    Device d;
    make(&d, DEV_PUMP, "INIT-1");
    CHECK_INT(d.power, 1);
    CHECK(d.hmin == 30 && d.hmax == 70 && d.water_vol == 10);
    CHECK_INT(d.n_water_times, 2);
    CHECK(d.logf != NULL);
    dev_log(&d, "xin chao %d", 42);
    CHECK(log_has(&d, "] xin chao 42"));
    fclose(d.logf);

    // Khong mo duoc file log thi van chay binh thuong
    Device e;
    make(&e, DEV_SENSOR, "khong_co_thu_muc/X");
    CHECK(e.logf == NULL);
    dev_log(&e, "khong ghi file");
    dev_save_state(&e);                 // khong tao duoc file trang thai
    CHECK_INT(dev_load_state(&e), -1);
}

static void test_state_save_and_load(void){
    Device d, e;
    make(&d, DEV_PUMP, "STATE-1");
    char tok[32];
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s hmin=20 hmax=80 vol=5 times=05:00,11:30", tok), RC_OK);
    CHECK_INT(cmd(&d, "CHPASS %s pw moi", tok), RC_OK);
    CHECK_INT(cmd(&d, "POWER %s OFF", tok), RC_OK);

    make(&e, DEV_PUMP, "STATE-1");
    CHECK_INT(dev_load_state(&e), 0);
    CHECK_STR(e.password, "moi");
    CHECK_INT(e.power, 0);
    CHECK(e.hmin == 20 && e.hmax == 80 && e.water_vol == 5);
    CHECK_INT(e.n_water_times, 2);
    CHECK_INT(e.water_times[1], 11 * 60 + 30);
    CHECK_INT(cmd(&e, "INFO %s", tok), RC_OK);

    // File trang thai co thong so mau thuan -> quay ve mac dinh; dong rac bi bo qua
    write_file("state/STATE-2.state", "type=PUMP\nrac\npassword=x\npower=1\nhmin=90\nhmax=10\n");
    Device f;
    make(&f, DEV_PUMP, "STATE-2");
    CHECK_INT(dev_load_state(&f), 0);
    CHECK_STR(f.password, "x");
    CHECK(f.hmin == 30 && f.hmax == 70);
    CHECK_INT(dev_load_state(&(Device){ .id = "KHONG-CO" }), -1);
}

static void test_failed_state_write_keeps_settings(void){
    Device d;
    char token[32];
    make(&d, DEV_PUMP, "UNSAVED-1");
    login(&d, "A", token);
    CHECK_INT(rename("state/UNSAVED-1.state", "state/UNSAVED-1.backup"), 0);
    CHECK_INT(mkdir("state/UNSAVED-1.state", 0700), 0);
    CHECK_INT(cmd(&d, "POWER %s OFF", token), RC_SERVER_ERROR);
    CHECK_INT(cmd(&d, "SET %s vol=20", token), RC_SERVER_ERROR);
    CHECK_INT(cmd(&d, "CHPASS %s pw new", token), RC_SERVER_ERROR);
    CHECK_INT(cmd(&d, "CONNECT A pw"), RC_SERVER_ERROR);
    CHECK_INT(d.power, 1);
    CHECK(d.water_vol == 10);
    CHECK_STR(d.password, "pw");
    CHECK_INT(cmd(&d, "INFO %s", token), RC_OK);
    fclose(d.logf);
}

/* ===================== Xac thuc ===================== */

static void test_connect_and_auth(void){
    Device d;
    char tok[32];
    make(&d, DEV_PUMP, "AUTH-1");

    char empty[] = "   ";
    CHECK_INT(dev_handle_command(&d, sv[0], empty, "p"), 0);      // dong rong: bo qua

    CHECK_INT(cmd(&d, "CONNECT A"), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "CONNECT A sai"), RC_WRONG_PASSWORD);
    CHECK(log_has(&d, "sai mat khau"));
    login(&d, "A", tok);
    CHECK_INT(strlen(tok), TOKEN_LEN);
    CHECK_HAS(resp, "AUTH-1 PUMP");

    CHECK_INT(cmd(&d, "BAY %s", tok), RC_UNKNOWN_CMD);
    CHECK_INT(cmd(&d, "INFO"), RC_UNAUTHORIZED);
    CHECK_INT(cmd(&d, "INFO 0000000000000000"), RC_UNAUTHORIZED);
    CHECK_INT(cmd(&d, "info %s", tok), RC_OK);                    // khong phan biet hoa thuong

    CHECK_INT(cmd(&d, "QUIT"), RC_OK);
    CHECK_INT(last_ret, 1);
}

static void test_session_reuse_and_eviction(void){
    Device d;
    char first[32], again[32], tok[32];
    make(&d, DEV_LIGHT, "SESS-1");
    login(&d, "APP-0", first);

    // Cung app ket noi lai: token cu bi thay
    login(&d, "APP-0", again);
    CHECK(strcmp(first, again) != 0);
    CHECK_INT(cmd(&d, "INFO %s", first), RC_UNAUTHORIZED);
    CHECK_INT(cmd(&d, "INFO %s", again), RC_OK);

    // Vuot qua MAX_SESSIONS: phien cu nhat bi thay the
    for (int i = 1; i <= MAX_SESSIONS; i++) {
        char app[16];
        g_sim_min = i;
        snprintf(app, sizeof(app), "APP-%d", i);
        login(&d, app, tok);
    }
    CHECK_INT(cmd(&d, "INFO %s", again), RC_UNAUTHORIZED);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
}

static void test_change_password(void){
    Device d;
    char a[32], b[32];
    char longpw[100];
    memset(longpw, 'p', sizeof(longpw) - 1);
    longpw[sizeof(longpw) - 1] = '\0';

    make(&d, DEV_SENSOR, "PASS-1");
    login(&d, "A", a);
    login(&d, "B", b);
    CHECK_INT(cmd(&d, "CHPASS %s pw", a), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "CHPASS %s pw %s", a, longpw), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "CHPASS %s sai moi", a), RC_WRONG_PASSWORD);
    CHECK_INT(cmd(&d, "CHPASS %s pw moi", a), RC_OK);
    CHECK_STR(d.password, "moi");
    CHECK_INT(cmd(&d, "INFO %s", a), RC_OK);              // app doi mat khau giu token
    CHECK_INT(cmd(&d, "INFO %s", b), RC_UNAUTHORIZED);    // app khac phai ket noi lai
    CHECK_INT(cmd(&d, "CONNECT B pw"), RC_WRONG_PASSWORD);
    CHECK_INT(cmd(&d, "CONNECT B moi"), RC_OK);
}

/* ===================== Bat tat, thong tin ===================== */

static void test_power(void){
    Device d;
    char tok[32];
    make(&d, DEV_SENSOR, "PWR-1");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "POWER %s", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "POWER %s MAYBE", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "POWER %s OFF", tok), RC_OK);
    CHECK_INT(d.power, 0);
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_DEVICE_OFF);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "power=OFF");

    g_sim_min = 100;
    CHECK_INT(cmd(&d, "POWER %s on", tok), RC_OK);
    CHECK_INT(d.next_record, 100);                         // cam bien ghi ngay khi bat lai

    Device l;
    make(&l, DEV_LIGHT, "PWR-2");
    login(&l, "A", tok);
    CHECK_INT(cmd(&l, "POWER %s OFF", tok), RC_OK);
    CHECK_INT(cmd(&l, "POWER %s ON", tok), RC_OK);
}

static void test_info_each_type(void){
    Device d;
    char tok[32];

    make(&d, DEV_SENSOR, "INFO-S");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "id=INFO-S type=SENSOR power=ON day=1 time=00:00 interval=30 last_record=none");
    g_sim_min = 24 * 60 + 90;
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_OK);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "day=2 time=01:30");
    CHECK_HAS(resp, "last_record=Ngay2-01:30 humidity=55.0 n=35.0 p=30.0 k=32.0");

    make(&d, DEV_PUMP, "INFO-P");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "hmin=30 hmax=70 vol=10 times=06:00,17:00 humidity=55.0 total_water=0.0");

    make(&d, DEV_FERTILIZER, "INFO-F");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "nmin=20 pmin=15 kmin=18 conc=2 vol=5 n=35.0 p=30.0 k=32.0 total_fert=0.0");

    make(&d, DEV_LIGHT, "INFO-L");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "RUN %s 30", tok), RC_OK);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "watt=100 times=18:00-22:00 light=ON manual_min=30 energy_wh=0.0");
}

/* ===================== Thiet lap thong so ===================== */

static void test_set_pump(void){
    Device d;
    char tok[32];
    make(&d, DEV_PUMP, "SET-P");
    login(&d, "A", tok);

    CHECK_INT(cmd(&d, "SET %s", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s hmin", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s hmin=abc", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s hmin=150", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s hmin=", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s watt=5", tok), RC_BAD_REQUEST);         // khoa cua loai khac
    CHECK_INT(cmd(&d, "SET %s hmin=80", tok), RC_BAD_REQUEST);        // Hmin >= Hmax
    CHECK_HAS(resp, "Hmin");
    CHECK(d.hmin == 30);

    // Mot tham so sai thi khong ap dung tham so nao
    CHECK_INT(cmd(&d, "SET %s hmin=10 vol=-1", tok), RC_BAD_REQUEST);
    CHECK(d.hmin == 30);

    CHECK_INT(cmd(&d, "SET %s hmin=20 hmax=80 vol=2.5 times=05:00,23:59", tok), RC_OK);
    CHECK(d.hmin == 20 && d.hmax == 80 && d.water_vol == 2.5);
    CHECK_INT(d.water_times[1], 23 * 60 + 59);
    CHECK(log_has(&d, "cap nhat thong so: hmin=20 hmax=80 vol=2.5 times=05:00,23:59"));

    CHECK_INT(cmd(&d, "SET %s times=none", tok), RC_OK);
    CHECK_INT(d.n_water_times, 0);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "times=none");

    const char *bad_times[] = { "24:00", "06:60", "6h", "06:00x", ",", "",
                                "01:00,02:00,03:00,04:00,05:00,06:00,07:00,08:00,09:00" };
    for (size_t i = 0; i < sizeof(bad_times) / sizeof(bad_times[0]); i++)
        CHECK_INT(cmd(&d, "SET %s times=%s", tok, bad_times[i]), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s times=01:00,02:00,03:00,04:00,05:00,06:00,07:00,08:00", tok), RC_OK);
    CHECK_INT(d.n_water_times, MAX_SLOTS);
}

static void test_set_other_types(void){
    Device d;
    char tok[32];

    make(&d, DEV_SENSOR, "SET-S");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s interval=0", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s hmin=1", tok), RC_BAD_REQUEST);
    g_sim_min = 10;
    CHECK_INT(cmd(&d, "SET %s interval=15", tok), RC_OK);
    CHECK_INT(d.interval, 15);
    CHECK_INT(d.next_record, 25);

    make(&d, DEV_FERTILIZER, "SET-F");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s nmin=1 pmin=2 kmin=3 conc=4 vol=6", tok), RC_OK);
    CHECK(d.nmin == 1 && d.pmin == 2 && d.kmin == 3 && d.conc == 4 && d.fert_vol == 6);
    CHECK_INT(cmd(&d, "SET %s conc=0", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s times=none", tok), RC_BAD_REQUEST);

    make(&d, DEV_LIGHT, "SET-L");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s watt=250 times=22:00-02:00,05:00-06:30", tok), RC_OK);
    CHECK(d.watt == 250);
    CHECK_INT(d.n_light_slots, 2);
    CHECK_INT(cmd(&d, "INFO %s", tok), RC_OK);
    CHECK_HAS(resp, "times=22:00-02:00,05:00-06:30");
    CHECK_INT(cmd(&d, "SET %s times=none", tok), RC_OK);
    CHECK_INT(d.n_light_slots, 0);
    const char *bad_slots[] = { "18:00", "18:00-18:00", "18:00-25:00", "x-19:00", ",",
                                "1:00-2:00,2:00-3:00,3:00-4:00,4:00-5:00,5:00-6:00,6:00-7:00,7:00-8:00,8:00-9:00,9:00-10:00" };
    for (size_t i = 0; i < sizeof(bad_slots) / sizeof(bad_slots[0]); i++)
        CHECK_INT(cmd(&d, "SET %s times=%s", tok, bad_slots[i]), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "SET %s watt=0", tok), RC_BAD_REQUEST);
}

static void test_set_many_params(void){
    Device d;
    char tok[32], line[4096];
    make(&d, DEV_PUMP, "SET-MANY");
    login(&d, "A", tok);
    // Rat nhieu tham so: chuoi ghi log bi cat ngan nhung lenh van thanh cong
    int len = snprintf(line, sizeof(line), "SET %s", tok);
    for (int i = 0; i < 100; i++) len += snprintf(line + len, sizeof(line) - len, " vol=%d", i + 1);
    CHECK_INT(cmd(&d, "%s", line), RC_OK);
    CHECK_HAS(resp, "100 thong so");
    CHECK(d.water_vol == 100);
}

static void test_reset(void){
    Device d;
    char tok[32];
    make(&d, DEV_LIGHT, "RESET-1");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s watt=999 times=none", tok), RC_OK);
    CHECK_INT(cmd(&d, "RESET %s", tok), RC_OK);
    CHECK(d.watt == 100);
    CHECK_INT(d.n_light_slots, 1);
    CHECK(log_has(&d, "khoi tao lai thong so mac dinh"));
}

/* ===================== Dieu khien truc tiep ===================== */

static void test_run_each_type(void){
    Device d;
    char tok[32];

    make(&d, DEV_SENSOR, "RUN-S");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_OK);
    CHECK_HAS(resp, "Do am=55.0%");
    CHECK_INT(d.last_record_at, 0);

    make(&d, DEV_PUMP, "RUN-P");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "RUN %s abc", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "RUN %s 0", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "RUN %s 2", tok), RC_OK);
    CHECK(g_plots[0].env.humidity == 58.0);
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_OK);                 // mac dinh V = 10 lit
    CHECK(g_plots[0].env.humidity == 73.0);
    CHECK(d.total_water == 12.0);
    g_plots[0].env.humidity = 99;
    CHECK_INT(cmd(&d, "RUN %s 10", tok), RC_OK);
    CHECK(g_plots[0].env.humidity == 100.0);                           // khong vuot 100%

    make(&d, DEV_FERTILIZER, "RUN-F");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "RUN %s x", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_OK);                 // 2 g/l x 5 l = 10 g
    CHECK(d.total_fert == 10.0);
    CHECK(g_plots[0].env.n == 40.0);
    CHECK_INT(cmd(&d, "RUN %s 1", tok), RC_OK);
    CHECK(d.total_fert == 12.0);

    make(&d, DEV_LIGHT, "RUN-L");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "RUN %s", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "RUN %s -5", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "RUN %s 10", tok), RC_OK);
    CHECK_HAS(resp, "BAT");
    CHECK_INT(d.light_state, 1);
    CHECK_INT(cmd(&d, "RUN %s 0", tok), RC_OK);               // huy bat thu cong (00:00 ngoai lich)
    CHECK_HAS(resp, "TAT");
    CHECK_INT(d.light_state, 0);
}

/* ===================== Log ===================== */

static void test_log(void){
    Device d;
    char tok[32], line[512];
    make(&d, DEV_PUMP, "LOG-1");
    login(&d, "A", tok);
    for (int i = 0; i < 5; i++) dev_log(&d, "su kien %d", i);

    CHECK_INT(cmd(&d, "LOG %s 3", tok), RC_LIST);
    CHECK_STR(resp, "210 3");
    for (int i = 2; i < 5; i++) {
        char want[32];
        snprintf(want, sizeof(want), "su kien %d", i);
        CHECK_INT(recv_line(sv[1], &rsb, line, sizeof(line), 1000), 1);
        CHECK_HAS(line, want);
    }

    CHECK_INT(cmd(&d, "LOG %s 0", tok), RC_LIST);              // n < 1 -> 1 dong
    CHECK_STR(resp, "210 1");
    recv_line(sv[1], &rsb, line, sizeof(line), 1000);

    CHECK_INT(cmd(&d, "LOG %s", tok), RC_LIST);                // mac dinh 20, file chi co 6 dong
    CHECK_STR(resp, "210 6");
    for (int i = 0; i < 6; i++) recv_line(sv[1], &rsb, line, sizeof(line), 1000);

    for (int i = 0; i < 250; i++) dev_log(&d, "nhieu %d", i);
    CHECK_INT(cmd(&d, "LOG %s 100000", tok), RC_LIST);         // toi da 200 dong
    CHECK_STR(resp, "210 200");
    for (int i = 0; i < 200; i++) recv_line(sv[1], &rsb, line, sizeof(line), 1000);
    CHECK_HAS(line, "nhieu 249");

    // File log lon: chi doc phan duoi nhung van dung cac dong cuoi
    for (int i = 0; i < 5000; i++) dev_log(&d, "lon %d", i);
    CHECK_INT(cmd(&d, "LOG %s 3", tok), RC_LIST);
    CHECK_STR(resp, "210 3");
    for (int i = 4997; i < 5000; i++) {
        char want[32];
        snprintf(want, sizeof(want), "] lon %d", i);
        CHECK_INT(recv_line(sv[1], &rsb, line, sizeof(line), 1000), 1);
        CHECK_HAS(line, want);
    }
    CHECK_INT(cmd(&d, "LOG %s 200", tok), RC_LIST);
    CHECK_STR(resp, "210 200");
    for (int i = 0; i < 200; i++) recv_line(sv[1], &rsb, line, sizeof(line), 1000);
    CHECK_HAS(line, "] lon 4999");

    // Khong co file log
    fclose(d.logf);
    d.logf = NULL;
    unlink("logs/LOG-1.log");
    CHECK_INT(cmd(&d, "LOG %s", tok), RC_LIST);
    CHECK_STR(resp, "210 0");
}

/* ===================== Mo phong theo thoi gian ===================== */

static void test_env_tick(void){
    reset_world();
    for (int i = 0; i < 100; i++) env_tick(&g_plots[0].env);
    CHECK(g_plots[0].env.humidity < 55.0 && g_plots[0].env.humidity > 40.0);
    CHECK(g_plots[0].env.n < 35.0);
    g_plots[0].env = (Environment){ 0, 0, 0, 0 };
    for (int i = 0; i < 10; i++) env_tick(&g_plots[0].env);
    CHECK(g_plots[0].env.humidity >= 0 && g_plots[0].env.n >= 0 && g_plots[0].env.p >= 0 && g_plots[0].env.k >= 0);
}

static void test_tick_sensor(void){
    Device d;
    make(&d, DEV_SENSOR, "TICK-S");
    g_sim_min = 29;
    dev_tick(&d);
    CHECK_INT(d.last_record_at, -1);
    g_sim_min = 30;
    dev_tick(&d);
    CHECK_INT(d.last_record_at, 30);
    CHECK_INT(d.next_record, 60);
    CHECK(log_has(&d, "Ghi nhan: do am=55.0%"));

    d.power = 0;
    g_sim_min = 60;
    dev_tick(&d);
    CHECK_INT(d.last_record_at, 30);                           // tat thi khong ghi
}

static void test_tick_pump(void){
    Device d;
    make(&d, DEV_PUMP, "TICK-P");

    // Lich tuoi 06:00, do am <= Hmax -> tuoi
    g_sim_min = 6 * 60;
    g_plots[0].env.humidity = 50;
    dev_tick(&d);
    CHECK(d.total_water == 10);
    CHECK(g_plots[0].env.humidity == 65);
    CHECK(log_has(&d, "lich tuoi 06:00"));

    // Lich tuoi 17:00, do am > Hmax -> bo qua
    g_sim_min = 17 * 60;
    g_plots[0].env.humidity = 80;
    dev_tick(&d);
    CHECK(d.total_water == 10);
    CHECK(log_has(&d, "Bo qua lich tuoi 17:00"));

    // Do am < Hmin -> tuoi tu dong, sau do cho het thoi gian chong lap
    g_sim_min = 500;
    g_plots[0].env.humidity = 20;
    dev_tick(&d);
    CHECK(d.total_water == 20);
    CHECK(log_has(&d, "< Hmin 30%"));
    g_sim_min = 505;
    g_plots[0].env.humidity = 20;
    dev_tick(&d);
    CHECK(d.total_water == 20);
    g_sim_min = 515;
    dev_tick(&d);
    CHECK(d.total_water == 30);

    // Thiet bi tat: khong tuoi
    d.power = 0;
    g_sim_min = 600;
    g_plots[0].env.humidity = 5;
    dev_tick(&d);
    CHECK(d.total_water == 30);
}

static void test_tick_fertilizer(void){
    Device d;
    make(&d, DEV_FERTILIZER, "TICK-F");
    g_sim_min = 100;
    dev_tick(&d);
    CHECK(d.total_fert == 0);                                  // du dinh duong

    g_plots[0].env.k = 10;                                              // K < Kmin
    dev_tick(&d);
    CHECK(d.total_fert == 10);
    CHECK(g_plots[0].env.k == 15);
    CHECK(log_has(&d, "dinh duong duoi nguong"));

    g_sim_min = 105;
    dev_tick(&d);
    CHECK(d.total_fert == 10);                                 // dang trong thoi gian cho
    g_sim_min = 115;
    dev_tick(&d);
    CHECK(d.total_fert == 20);
}

static void test_tick_light(void){
    Device d;
    char tok[32];
    make(&d, DEV_LIGHT, "TICK-L");

    g_sim_min = 17 * 60;
    dev_tick(&d);
    CHECK_INT(d.light_state, 0);
    g_sim_min = 19 * 60;
    dev_tick(&d);
    CHECK_INT(d.light_state, 1);
    CHECK(d.energy_wh > 1.66 && d.energy_wh < 1.67);           // 100 W trong 1 phut
    CHECK(log_has(&d, "Bat den 100 W (theo lich)"));
    g_sim_min = 22 * 60;
    dev_tick(&d);
    CHECK_INT(d.light_state, 0);

    // Khung gio qua nua dem
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s times=23:00-02:00", tok), RC_OK);
    g_sim_min = 23 * 60 + 30;
    dev_tick(&d);
    CHECK_INT(d.light_state, 1);
    g_sim_min = 24 * 60 + 60;
    dev_tick(&d);
    CHECK_INT(d.light_state, 1);
    g_sim_min = 24 * 60 + 3 * 60;
    dev_tick(&d);
    CHECK_INT(d.light_state, 0);

    // Bat thu cong roi tu tat khi het gio
    CHECK_INT(cmd(&d, "RUN %s 5", tok), RC_OK);
    CHECK(log_has(&d, "thu cong"));
    g_sim_min += 5;
    dev_tick(&d);
    CHECK_INT(d.light_state, 0);

    // Tat nguon thi den tat
    CHECK_INT(cmd(&d, "RUN %s 60", tok), RC_OK);
    d.power = 0;
    dev_tick(&d);
    CHECK_INT(d.light_state, 0);
}

static void test_gardens_have_separate_soil(void){
    reset_world();
    Device pump, sensor;
    dev_init(&pump, DEV_PUMP, "SOIL-P", "pw", 1);
    dev_init(&sensor, DEV_SENSOR, "SOIL-S", "pw", 2);
    plot_init(&g_plots[1], "Khac");
    sensor.plot = &g_plots[1];
    char tok[40];
    login(&pump, "A", tok);
    CHECK_INT(cmd(&pump, "RUN %s 10", tok), RC_OK);
    CHECK(g_plots[0].env.humidity == 70.0);
    CHECK(g_plots[1].env.humidity == 55.0);             // tuoi vuon nay, vuon kia khong am len
    login(&sensor, "A", tok);
    CHECK_INT(cmd(&sensor, "RUN %s", tok), RC_OK);
    CHECK_HAS(resp, "Do am=55.0%");
    env_tick(&g_plots[1].env);
    CHECK(g_plots[1].env.humidity < 55.0 && g_plots[0].env.humidity == 70.0);
}

/* ===================== Tu choi du lieu sai ===================== */

static void test_app_id_rules(void){
    char longest[sizeof(((Session *)0)->app_id) + 1];
    memset(longest, 'A', sizeof(longest) - 1);
    longest[sizeof(longest) - 1] = '\0';
    CHECK(!dev_valid_app_id(NULL));
    CHECK(!dev_valid_app_id(""));
    CHECK(!dev_valid_app_id("co cach"));
    CHECK(!dev_valid_app_id("dieu\x01khien"));
    CHECK(!dev_valid_app_id(longest));
    CHECK(dev_valid_app_id(longest + 1));

    Device d;
    make(&d, DEV_PUMP, "RULE-1");
    CHECK_INT(cmd(&d, "CONNECT"), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "CONNECT %s pw", longest), RC_BAD_REQUEST);
}

static void test_state_ignores_bad_sessions(void){
    const char *good = "0123456789abcdef";
    write_file("state/BADS-1.state", "type=PUMP\npassword=pw\npower=1\n"
               "session=abc A 1\n" "session=0123456789abcdefZ F 1\n" "session=0123456789abcdeZ B 1\n" "session=1111111111111111 C -1\n"
               "session=2222222222222222 D 1 thua\n" "session=3333333333333333 E\n"
               "session=4444444444444444 A234567890123456789012345678901234567890123456789012345678901234 1\n"
               "session=0123456789abcdef OK 5\n");
    Device d;
    make(&d, DEV_PUMP, "BADS-1");
    CHECK_INT(dev_load_state(&d), 0);
    CHECK_INT(cmd(&d, "INFO %s", good), RC_OK);
    CHECK_STR(d.sessions[0].app_id, "OK");
    CHECK_STR(d.sessions[1].token, "");                        // khong phien sai nao duoc nhan
    const char *bad[] = { "abc", "0123456789abcdeZ", "1111111111111111", "2222222222222222",
                          "3333333333333333", "4444444444444444" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK_INT(cmd(&d, "INFO %s", bad[i]), RC_UNAUTHORIZED);

    // ID nay truoc day la loai thiet bi khac: khong dung lai token cu
    Device other;
    make(&other, DEV_LIGHT, "BADS-1");
    CHECK_INT(dev_load_state(&other), 0);
    CHECK_INT(cmd(&other, "INFO %s", good), RC_UNAUTHORIZED);

    // Nhieu phien hon suc chua: chi nap MAX_SESSIONS phien dau
    FILE *f = fopen("state/BADS-2.state", "w");
    CHECK(f != NULL);
    for (int i = 0; i <= MAX_SESSIONS; i++) fprintf(f, "session=%016x APP-%d 1\n", i + 1, i);
    fclose(f);
    make(&d, DEV_PUMP, "BADS-2");
    CHECK_INT(dev_load_state(&d), 0);
    CHECK_INT(cmd(&d, "INFO %016x", MAX_SESSIONS), RC_OK);
    CHECK_INT(cmd(&d, "INFO %016x", MAX_SESSIONS + 1), RC_UNAUTHORIZED);

    // Doc loi giua chung: giu nguyen thiet bi
    CHECK_INT(mkdir("state/BADS-3.state", 0700), 0);
    make(&d, DEV_PUMP, "BADS-3");
    CHECK_INT(dev_load_state(&d), -1);
    CHECK_STR(d.password, "pw");
}

static void test_reject_special_values(void){
    Device d;
    char tok[32];
    make(&d, DEV_PUMP, "SPEC-1");
    login(&d, "A", tok);
    const char *bad[] = { "hmin=nan", "hmin=inf", "hmin=-1", "times=-1:00", "times=05:-1" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK_INT(cmd(&d, "SET %s %s", tok, bad[i]), RC_BAD_REQUEST);
    CHECK(d.hmin == 30);
    CHECK_INT(cmd(&d, "CHPASS %s", tok), RC_BAD_REQUEST);
    CHECK_INT(cmd(&d, "CHPASS %s pw a\rb", tok), RC_BAD_REQUEST);   // CR se lam hong file trang thai
    CHECK_STR(d.password, "pw");

    make(&d, DEV_LIGHT, "SPEC-2");
    login(&d, "A", tok);
    CHECK_INT(cmd(&d, "SET %s hmin=1", tok), RC_BAD_REQUEST);
}

static void test_evicts_oldest_session(void){
    Device d;
    char tok[32];
    make(&d, DEV_LIGHT, "EVICT-1");
    for (int i = 0; i < MAX_SESSIONS; i++) {
        snprintf(d.sessions[i].token, sizeof(d.sessions[i].token), "%016x", i + 1);
        snprintf(d.sessions[i].app_id, sizeof(d.sessions[i].app_id), "APP-%d", i);
        d.sessions[i].created = i == 100 ? 1 : 50;             // phien cu nhat nam o giua
    }
    g_sim_min = 60;
    login(&d, "MOI", tok);
    CHECK_STR(d.sessions[100].app_id, "MOI");
    CHECK_INT(cmd(&d, "INFO %016x", 101), RC_UNAUTHORIZED);
    CHECK_INT(cmd(&d, "INFO %016x", 1), RC_OK);
}

static void test_fertilizer_each_nutrient(void){
    Device d;
    make(&d, DEV_FERTILIZER, "NPK-1");
    g_sim_min = 100;
    g_plots[0].env.n = 10;                                     // chi thieu N
    dev_tick(&d);
    CHECK(d.total_fert == 10);
    g_plots[0].env = (Environment){ 55, 35, 5, 32 };           // chi thieu P
    g_sim_min = 200;
    dev_tick(&d);
    CHECK(d.total_fert == 20);
}

static void test_log_skips_blank_lines(void){
    Device d;
    char tok[32], line[512];
    make(&d, DEV_PUMP, "BLANK-1");
    login(&d, "A", tok);
    fputs("\n\n", d.logf);
    dev_log(&d, "sau dong trong");
    CHECK_INT(cmd(&d, "LOG %s 10", tok), RC_LIST);
    CHECK_STR(resp, "210 2");
    for (int i = 0; i < 2; i++) CHECK_INT(recv_line(sv[1], &rsb, line, sizeof(line), 1000), 1);
    CHECK_HAS(line, "sau dong trong");
}

int main(void){
    fprintf(stderr, "== test_device ==\n");
    mkdir("logs", 0755);
    mkdir("state", 0755);
    socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
    freopen("/dev/null", "w", stdout);     // dev_log in them ra stdout

    RUN_TEST(test_type_names);
    RUN_TEST(test_init_defaults_and_log);
    RUN_TEST(test_state_save_and_load);
    RUN_TEST(test_failed_state_write_keeps_settings);
    RUN_TEST(test_connect_and_auth);
    RUN_TEST(test_session_reuse_and_eviction);
    RUN_TEST(test_change_password);
    RUN_TEST(test_power);
    RUN_TEST(test_info_each_type);
    RUN_TEST(test_set_pump);
    RUN_TEST(test_set_other_types);
    RUN_TEST(test_set_many_params);
    RUN_TEST(test_reset);
    RUN_TEST(test_run_each_type);
    RUN_TEST(test_log);
    RUN_TEST(test_env_tick);
    RUN_TEST(test_tick_sensor);
    RUN_TEST(test_tick_pump);
    RUN_TEST(test_tick_fertilizer);
    RUN_TEST(test_tick_light);
    RUN_TEST(test_gardens_have_separate_soil);
    RUN_TEST(test_app_id_rules);
    RUN_TEST(test_state_ignores_bad_sessions);
    RUN_TEST(test_reject_special_values);
    RUN_TEST(test_evicts_oldest_session);
    RUN_TEST(test_fertilizer_each_nutrient);
    RUN_TEST(test_log_skips_blank_lines);
    return TEST_SUMMARY("test_device");
}
