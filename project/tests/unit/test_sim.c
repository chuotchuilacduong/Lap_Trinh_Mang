/*
 * Unit test cho device/garden_sim.c: doc cau hinh, mo cong, vong lap poll().
 * Nhung truc tiep file nguon de goi duoc cac ham static; main() doi ten thanh sim_main().
 */
#include "test.h"

#define main sim_main
#include "../../device/garden_sim.c"
#undef main

#include <pthread.h>
#include <sys/resource.h>

static void reset_sim(void){
    n_devices = 0;
    running = 1;
    scan_port = DEFAULT_SCAN_PORT;
    speed = 10;
    g_sim_min = 0;
}

static int udp_bound_no_reuse(int port){
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = INADDR_ANY };
    bind(fd, (struct sockaddr *)&a, sizeof(a));
    return fd;
}

static int wait_port(int port){
    for (int i = 0; i < 200; i++) {
        int fd = tcp_connect("127.0.0.1", port, 100);
        if (fd >= 0) return fd;
        usleep(20000);
    }
    return -1;
}

static void test_load_config(void){
    reset_sim();
    CHECK_INT(load_config("khong_co.conf"), -1);

    write_file("a.conf", "# ghi chu\n\n  speed 30\nscan_port 19702\nsensor S1 pw 17701\n"
                         "dong rac\ntoaster T1 pw 1\npump P1 pw 17702\n");
    reset_sim();
    CHECK_INT(load_config("a.conf"), 0);
    CHECK_INT(n_devices, 2);
    CHECK_INT(speed, 30);
    CHECK_INT(scan_port, 19702);
    CHECK_INT(devices[1].type, DEV_PUMP);
    CHECK_STR(devices[1].id, "P1");

    write_file("dup.conf", "sensor S1 a 1\npump S1 b 2\n");
    reset_sim();
    CHECK_INT(load_config("dup.conf"), -1);

    write_file("empty.conf", "# khong co thiet bi\n");
    reset_sim();
    CHECK_INT(load_config("empty.conf"), -1);

    char big[2048] = "";
    for (int i = 0; i < MAX_DEVICES + 1; i++) {
        char line[64];
        snprintf(line, sizeof(line), "light L%d pw %d\n", i, 18000 + i);
        strcat(big, line);
    }
    write_file("big.conf", big);
    reset_sim();
    CHECK_INT(load_config("big.conf"), 0);
    CHECK_INT(n_devices, MAX_DEVICES);
}

static void test_load_gardens(void){
    write_file("g.conf", "sensor S0 pw 1\ngarden Rau\nsensor S1 pw 2\npump P1 pw 3\n"
                         "garden Hoa\nsensor S2 pw 4\ngarden\tRau\r\nlight L1 pw 5\n");
    reset_sim();
    CHECK_INT(load_config("g.conf"), 0);
    CHECK_INT(g_nplots, 3);
    CHECK_STR(devices[0].plot->name, "");
    CHECK_STR(devices[1].plot->name, "Rau");
    CHECK(devices[1].plot == devices[2].plot);
    CHECK_STR(devices[3].plot->name, "Hoa");
    CHECK(devices[4].plot == devices[1].plot);            // khai bao lai vuon cu

    // Khong con vuon thua khi moi thiet bi deu co vuon
    write_file("g1.conf", "garden Rau\nsensor S1 pw 2\n");
    reset_sim();
    CHECK_INT(load_config("g1.conf"), 0);
    CHECK_INT(g_nplots, 1);
    CHECK_STR(g_plots[0].name, "Rau");

    const char *bad[] = { "garden\nsensor S1 pw 2\n", "garden Hai Tu\nsensor S1 pw 2\n",
                          "garden -\nsensor S1 pw 2\n", "garden a|b\nsensor S1 pw 2\n",
                          "garden 12345678901234567890123456789012\nsensor S1 pw 2\n" };
    for (int i = 0; i < 5; i++) {
        write_file("bad.conf", bad[i]);
        reset_sim();
        CHECK_INT(load_config("bad.conf"), -1);
    }
    char big[1024] = "sensor S0 pw 1\n";
    for (int i = 0; i < MAX_PLOTS; i++) sprintf(big + strlen(big), "garden G%d\n", i);
    write_file("many.conf", big);
    reset_sim();
    CHECK_INT(load_config("many.conf"), -1);
}

static void test_open_udp(void){
    int a = open_udp(19703);
    CHECK(a >= 0);
    int b = open_udp(19703);              // SO_REUSEADDR: nhieu vuon cung nghe 1 cong quet
    CHECK(b >= 0);
    close(a);
    close(b);

    int busy = udp_bound_no_reuse(19704);
    CHECK_INT(open_udp(19704), -1);
    close(busy);
}

static void test_main_errors(void){
    char *a1[] = { "sim" };
    reset_sim();
    CHECK_INT(sim_main(1, a1), 1);

    char *a2[] = { "sim", "khong_co.conf" };
    reset_sim();
    CHECK_INT(sim_main(2, a2), 1);

    // Cong quet UDP da bi chiem (cung kiem tra tham so -s, -p)
    write_file("e1.conf", "sensor E1 pw 17711\n");
    int busy = udp_bound_no_reuse(19713);
    char *a3[] = { "sim", "e1.conf", "-s", "0", "-p", "19713" };
    reset_sim();
    CHECK_INT(sim_main(6, a3), 1);
    CHECK_INT(speed, 1);
    close(busy);

    // Cong TCP cua thiet bi da bi chiem
    write_file("e2.conf", "scan_port 19714\nsensor E2 pw 17712\n");
    int lfd = tcp_listen(17712);
    char *a4[] = { "sim", "e2.conf" };
    reset_sim();
    CHECK_INT(sim_main(2, a4), 1);
    close(lfd);

    write_file("locked.conf", "scan_port 19714\nsensor E3 pw 17713\n");
    reset_sim();
    Device same_id = { .id = "E3" };
    int owner = lock_device(&same_id);
    CHECK(owner >= 0);
    char *a5[] = { "sim", "locked.conf" };
    CHECK_INT(sim_main(2, a5), 1);
    CHECK(access("state/E3.state", F_OK) < 0);
    CHECK(access("logs/E3.log", F_OK) < 0);
    close(owner);
    owner = lock_device(&same_id);
    CHECK(owner >= 0);
    close(owner);
}

typedef struct {
    int argc;
    char **argv;
    int ret;
} MainArgs;

static void *main_thread(void *p){
    MainArgs *a = p;
    a->ret = sim_main(a->argc, a->argv);
    return NULL;
}

static void check_scan(void){
    int u = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in dst = { .sin_family = AF_INET, .sin_port = htons(19701) };
    inet_pton(AF_INET, "127.0.0.1", &dst.sin_addr);
    sendto(u, "HELLO\r\n", 7, 0, (struct sockaddr *)&dst, sizeof(dst));   // bi bo qua
    sendto(u, "SCAN TEST\r\n", 11, 0, (struct sockaddr *)&dst, sizeof(dst));

    char buf[256], all[512] = "";
    for (int i = 0; i < 2; i++) {
        struct pollfd pfd = { .fd = u, .events = POLLIN };
        if (poll(&pfd, 1, 2000) <= 0) break;
        ssize_t n = recv(u, buf, sizeof(buf) - 1, 0);
        buf[n > 0 ? n : 0] = '\0';
        strcat(all, buf);
    }
    CHECK_HAS(all, "DEVICE S1 SENSOR 17701 ON -\r\n");
    CHECK_HAS(all, "DEVICE L1 LIGHT 17702 ON Hoa\r\n");
    close(u);
}

static void check_tcp_session(void){
    StreamBuf sb;
    char line[MAX_LINE];
    int c = tcp_connect("127.0.0.1", 17701, 1000);
    CHECK(c >= 0);
    sb_init(&sb);

    // 2 lenh trong 1 lan gui
    send_all(c, "CONNECT A pw\r\nINFO sai\r\n", 24);
    CHECK_INT(recv_line(c, &sb, line, sizeof(line), 2000), 1);
    CHECK(strncmp(line, "200 ", 4) == 0);
    CHECK_INT(recv_line(c, &sb, line, sizeof(line), 2000), 1);
    CHECK(strncmp(line, "401 ", 4) == 0);

    // Dong vuot qua MAX_LINE
    char big[2001];
    memset(big, 'x', 2000);
    big[2000] = '\n';
    send_all(c, big, sizeof(big));
    CHECK_INT(recv_line(c, &sb, line, sizeof(line), 2000), 1);
    CHECK_HAS(line, "400 Thong diep qua dai");

    send_linef(c, "QUIT");
    CHECK_INT(recv_line(c, &sb, line, sizeof(line), 2000), 1);
    CHECK_STR(line, "200 Tam biet");
    CHECK_INT(recv_line(c, &sb, line, sizeof(line), 2000), 0);   // server da dong
    close(c);

    // Client ngat dot ngot
    c = tcp_connect("127.0.0.1", 17701, 1000);
    close(c);
}

static void check_connection_limit(void){
    static int fds[MAX_CONNS + 1];
    StreamBuf sb;
    char line[MAX_LINE];
    for (int i = 0; i <= MAX_CONNS; i++) fds[i] = tcp_connect("127.0.0.1", 17702, 2000);
    sb_init(&sb);
    CHECK(fds[MAX_CONNS] >= 0);
    CHECK_INT(recv_line(fds[MAX_CONNS], &sb, line, sizeof(line), 10000), 1);
    CHECK(strncmp(line, "500 ", 4) == 0);
    for (int i = 0; i <= MAX_CONNS; i++) close(fds[i]);
}

static void test_main_loop(void){
    write_file("run.conf", "scan_port 19701\nsensor S1 pw 17701\ngarden Hoa\nlight L1 pw 17702\n");
    char *argv[] = { "sim", "run.conf", "-s", "600" };
    MainArgs args = { 4, argv, -1 };
    reset_sim();
    pthread_t th;
    pthread_create(&th, NULL, main_thread, &args);

    int probe = wait_port(17702);
    CHECK(probe >= 0);
    close(probe);

    check_scan();
    check_tcp_session();
    usleep(300000);                       // ~180 phut mo phong troi qua
    check_connection_limit();

    kill(getpid(), SIGTERM);              // dung nhu khi nguoi dung nhan Ctrl+C
    pthread_join(th, NULL);
    CHECK_INT(args.ret, 0);
    CHECK(g_sim_min > 60);

    char buf[65536];
    read_file("logs/S1.log", buf, sizeof(buf));
    CHECK_HAS(buf, "Ghi nhan: do am");
    CHECK_HAS(buf, "ket noi thanh cong");
    CHECK_HAS(buf, "Tat chuong trinh mo phong");
    read_file("state/L1.state", buf, sizeof(buf));
    CHECK_HAS(buf, "type=LIGHT");
}

static void test_restore_checkpoint(void){
    Device previous[2], restored[2];
    dev_init(&previous[0], DEV_PUMP, "CP-A", "pw", 1);
    dev_init(&previous[1], DEV_SENSOR, "CP-B", "pw", 2);
    g_start_tod = 60;
    g_sim_min = 200;
    g_plots[0].env = (Environment){ 80, 20, 10, 50 };
    previous[0].total_water = 12.5;
    previous[0].last_auto = 199;
    previous[1].last_reading = g_plots[0].env;
    previous[1].last_record_at = 180;
    CHECK_INT(sim_session_load(previous, 2), 1);
    CHECK_INT(sim_session_save(previous, 2), 0);

    dev_init(&restored[0], DEV_SENSOR, "CP-B", "pw", 2);
    dev_init(&restored[1], DEV_PUMP, "CP-A", "pw", 1);
    g_sim_min = 0;
    g_start_tod = 0;
    CHECK_INT(sim_session_load(restored, 2), 0);
    CHECK_INT(g_sim_min, 200);
    CHECK_INT(g_start_tod, 60);
    CHECK(g_plots[0].env.humidity == 80);
    CHECK(restored[1].total_water == 12.5);
    CHECK_INT(restored[1].last_auto, 199);
    CHECK_INT(restored[0].last_record_at, 180);
    CHECK(restored[0].last_reading.k == 50);
    CHECK_INT(sim_session_load(previous, 1), 1);

    write_file("state/CP-A.session", "GARDEN_SESSION 1 2 200 60\n80 20 10 50\nCP-A PUMP");
    CHECK_INT(sim_session_load(previous, 2), -1);
    CHECK_INT(errno, EINVAL);
}

static void set_plots(const char *a, const char *b){
    plot_init(&g_plots[0], a);
    if (b) plot_init(&g_plots[1], b);
    g_nplots = b ? 2 : 1;
}

static void test_restore_gardens(void){
    Device d;
    dev_init(&d, DEV_PUMP, "PL-A", "pw", 1);
    g_sim_min = 10;
    set_plots("Rau", "Hoa");
    g_plots[0].env.humidity = 80;
    g_plots[1].env.humidity = 20;
    CHECK_INT(sim_session_save(&d, 1), 0);

    set_plots("Hoa", "Rau");                               // doi thu tu trong cau hinh
    CHECK_INT(sim_session_load(&d, 1), 0);
    CHECK(g_plots[0].env.humidity == 20 && g_plots[1].env.humidity == 80);

    set_plots("Hoa", "Cay");                               // vuon khac -> mo phong moi
    CHECK_INT(sim_session_load(&d, 1), 1);
    CHECK(g_plots[0].env.humidity == 55);
    set_plots("Hoa", NULL);
    CHECK_INT(sim_session_load(&d, 1), 1);

    // Chi 1 vuon: dat ten hoac doi ten van giu dat cu
    set_plots("", NULL);
    g_plots[0].env.humidity = 33;
    CHECK_INT(sim_session_save(&d, 1), 0);
    set_plots("Moi", NULL);
    CHECK_INT(sim_session_load(&d, 1), 0);
    CHECK(g_plots[0].env.humidity == 33);
    CHECK_STR(g_plots[0].name, "Moi");

    // File cua ban cu: 1 manh dat chung cho moi vuon
    const char *row = "PL-A PUMP 0 -1 0 -15 0 0 0 0 0 7 0 0\n";
    char old[256];
    snprintf(old, sizeof(old), "GARDEN_SESSION 1 1 10 60\n44 20 10 50\n%s", row);
    write_file("state/PL-A.session", old);
    set_plots("Rau", "Hoa");
    CHECK_INT(sim_session_load(&d, 1), 0);
    CHECK(g_plots[0].env.humidity == 44 && g_plots[1].env.humidity == 44);
    CHECK(d.total_water == 7);

    const char *bad[] = { "GARDEN_SESSION 3 1 10 60 1\n- 44 20 10 50\n", "GARDEN_SESSION 1 1 10 60\n144 20 10 50\n",
                          "GARDEN_SESSION 2 1 10 60 0\n", "GARDEN_SESSION 2 1 10 60 2\nRau 44 20 10 50\nHoa 4",
                          "GARDEN_SESSION 2 1 10 60 2\nRau 44 20 10 50\nRau 44 20 10 50\n" };
    for (int i = 0; i < 5; i++) {
        write_file("state/PL-A.session", bad[i]);
        CHECK_INT(sim_session_load(&d, 1), -1);
    }
    set_plots("", NULL);
}

/* ===================== Tu choi du lieu sai ===================== */

static void test_config_rejects_bad_devices(void){
    const char *bad[] = { "sensor a/b pw 1\n", "sensor . pw 1\n", "sensor .. pw 1\n",
                          "sensor S1 pw 0\n", "sensor S1 pw -5\n", "sensor S1 pw 70000\n" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        write_file("bad_dev.conf", bad[i]);
        reset_sim();
        CHECK_INT(load_config("bad_dev.conf"), -1);
    }
    // Vuon khai bao ma khong co thiet bi van duoc giu; "gardens" khong phai tu khoa; dong cuoi chi co dau cach
    write_file("odd.conf", "garden A\ngarden B\ngardens X pw 1\nsensor S1 pw 2\n   ");
    reset_sim();
    CHECK_INT(load_config("odd.conf"), 0);
    CHECK_INT(n_devices, 1);
    CHECK_INT(g_nplots, 2);
    CHECK_STR(devices[0].plot->name, "B");
}

static void test_main_rejects_broken_files(void){
    // Khong mo duoc file trang thai (lien ket vong): khong duoc ghi de bang mac dinh
    write_file("e5.conf", "scan_port 19715\nsensor E5 pw 17715\n");
    CHECK_INT(symlink("E5.state", "state/E5.state"), 0);
    char *a1[] = { "sim", "e5.conf", "-x", "1" };
    reset_sim();
    CHECK_INT(sim_main(4, a1), 1);

    // File phien hong: dung lai va giu nguyen file de nguoi dung kiem tra
    write_file("e6.conf", "scan_port 19715\nsensor E6 pw 17716\n");
    write_file("state/E6.session", "hong");
    char *a2[] = { "sim", "e6.conf" };
    reset_sim();
    CHECK_INT(sim_main(2, a2), 1);
    char buf[64];
    read_file("state/E6.session", buf, sizeof(buf));
    CHECK_STR(buf, "hong");
}

#define SOIL "Rau 44 20 10 50\n"
#define ROW  "SV-A PUMP 0 -1 0 -15 0 0 0 0 0 7 0 0\n"

/* Nap 1 file phien co noi dung cho truoc */
static int load_session(Device *d, int count, const char *text){
    write_file("state/SV-A.session", text);
    return sim_session_load(d, count);
}

static void test_session_rejects_bad_header(void){
    Device d;
    dev_init(&d, DEV_PUMP, "SV-A", "pw", 1);
    set_plots("Rau", NULL);
    g_sim_min = 5;
    CHECK_INT(load_session(&d, 1, "GARDEN_SESSION 2 1 10 60 1\n" SOIL ROW), 0);     // ban hop le de doi chieu
    CHECK_INT(g_sim_min, 10);
    CHECK(d.total_water == 7);

    g_sim_min = 5;
    const char *header[] = { "", "RAC 2 1 10 60 1", "GARDEN_SESSION 0 1 10 60 1", "GARDEN_SESSION 2 0 10 60 1",
                             "GARDEN_SESSION 2 1 -1 60 1", "GARDEN_SESSION 2 1 4000000000000 60 1",
                             "GARDEN_SESSION 2 1 9000000000000000000 60 1", "GARDEN_SESSION 2 1 10 -1 1",
                             "GARDEN_SESSION 2 1 10 1440 1", "GARDEN_SESSION 2 1 10 60 x", "GARDEN_SESSION 2 1 10 60 99" };
    for (size_t i = 0; i < sizeof(header) / sizeof(header[0]); i++) {
        char text[512];
        snprintf(text, sizeof(text), "%s\n" SOIL ROW, header[i]);
        CHECK_INT(load_session(&d, 1, text), -1);
    }
    CHECK_INT(load_session(&d, 1, "GARDEN_SESSION 2 1 10 60 1\n"), -1);            // thieu dong vuon
    CHECK_INT(load_session(&d, 1, "GARDEN_SESSION 2 1 10 60 1\n" SOIL ROW "thua"), -1);
    CHECK_INT(errno, EINVAL);

    const char *soil[] = { "-1 20 10 50", "101 20 10 50", "44 -1 10 50", "44 1001 10 50", "44 20 -1 50",
                           "44 20 1001 50", "44 20 10 -1", "44 20 10 1001", "nan 20 10 50" };
    for (size_t i = 0; i < sizeof(soil) / sizeof(soil[0]); i++) {
        char text[512];
        snprintf(text, sizeof(text), "GARDEN_SESSION 2 1 10 60 1\nRau %s\n" ROW, soil[i]);
        CHECK_INT(load_session(&d, 1, text), -1);
    }
    CHECK_INT(g_sim_min, 5);                                                       // file hong khong lam doi gi
    set_plots("", NULL);
}

static void test_session_rejects_bad_device_row(void){
    Device d[2];
    dev_init(&d[0], DEV_LIGHT, "SV-A", "pw", 1);
    dev_init(&d[1], DEV_PUMP, "SV-B", "pw", 2);
    set_plots("Rau", NULL);
    g_sim_min = 5;
    // next last_record manual last_auto light | do am N P K | nuoc phan dien   (phut hien tai = 10)
    const char *row[] = { "-1 -1 0 -15 0 0 0 0 0 0 0 0",   "1451 -1 0 -15 0 0 0 0 0 0 0 0",
                          "0 -2 0 -15 0 0 0 0 0 0 0 0",    "0 11 0 -15 0 0 0 0 0 0 0 0",
                          "0 -1 -1 -15 0 0 0 0 0 0 0 0",   "0 -1 1451 -15 0 0 0 0 0 0 0 0",
                          "0 -1 0 -16 0 0 0 0 0 0 0 0",    "0 -1 0 11 0 0 0 0 0 0 0 0",
                          "0 -1 0 -15 2 0 0 0 0 0 0 0",    "0 -1 0 -15 -1 0 0 0 0 0 0 0",
                          "0 -1 0 -15 0 101 0 0 0 0 0 0",
                          "0 -1 0 -15 0 0 0 0 0 -1 0 0",   "0 -1 0 -15 0 0 0 0 0 inf 0 0",
                          "0 -1 0 -15 0 0 0 0 0 0 -1 0",   "0 -1 0 -15 0 0 0 0 0 0 nan 0",
                          "0 -1 0 -15 0 0 0 0 0 0 0 -1",   "0 -1 0 -15 0 0 0 0 0 0 0 inf",
                          "0 -1 0 -15 0 0 0 0 0 0 0" };
    char text[512];
    for (size_t i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        snprintf(text, sizeof(text), "GARDEN_SESSION 2 1 10 60 1\n" SOIL "SV-A LIGHT %s\n", row[i]);
        CHECK_INT(load_session(d, 1, text), -1);
    }
    CHECK_INT(g_sim_min, 5);

    // Danh sach thiet bi da doi -> bat dau phien moi; mot thiet bi ghi 2 lan -> file hong
    const char *zero = "0 -1 0 -15 1 0 0 0 0 0 0 0";
    snprintf(text, sizeof(text), "GARDEN_SESSION 2 1 10 60 1\n" SOIL "LA LIGHT %s\n", zero);
    CHECK_INT(load_session(d, 1, text), 1);
    snprintf(text, sizeof(text), "GARDEN_SESSION 2 1 10 60 1\n" SOIL "SV-A PUMP %s\n", zero);
    CHECK_INT(load_session(d, 1, text), 1);
    snprintf(text, sizeof(text), "GARDEN_SESSION 2 2 10 60 1\n" SOIL "SV-A LIGHT %s\nSV-A LIGHT %s\n", zero, zero);
    CHECK_INT(load_session(d, 2, text), -1);

    // Den dang sang: chi khoi phuc neu thiet bi con bat
    snprintf(text, sizeof(text), "GARDEN_SESSION 2 1 10 60 1\n" SOIL "SV-A LIGHT %s\n", zero);
    CHECK_INT(load_session(d, 1, text), 0);
    CHECK_INT(d[0].light_state, 1);
    d[0].power = 0;
    CHECK_INT(load_session(d, 1, text), 0);
    CHECK_INT(d[0].light_state, 0);
    set_plots("", NULL);
}

static void test_session_unreadable(void){
    Device d;
    dev_init(&d, DEV_PUMP, "SV-C", "pw", 1);
    CHECK_INT(mkdir("state/SV-C.session", 0700), 0);          // mo duoc nhung doc loi
    CHECK_INT(sim_session_load(&d, 1), -1);
    CHECK_INT(rmdir("state/SV-C.session"), 0);
    CHECK_INT(symlink("SV-C.session", "state/SV-C.session"), 0);   // khong mo duoc
    CHECK_INT(sim_session_load(&d, 1), -1);
}

int main(void){
    fprintf(stderr, "== test_sim ==\n");
    struct rlimit rl;
    getrlimit(RLIMIT_NOFILE, &rl);
    rl.rlim_cur = rl.rlim_max;
    setrlimit(RLIMIT_NOFILE, &rl);
    mkdir("logs", 0755);
    freopen("/dev/null", "w", stdout);     // bo log cua mo phong

    RUN_TEST(test_load_config);
    RUN_TEST(test_load_gardens);
    RUN_TEST(test_open_udp);
    RUN_TEST(test_main_errors);
    RUN_TEST(test_main_loop);
    RUN_TEST(test_restore_checkpoint);
    RUN_TEST(test_restore_gardens);
    RUN_TEST(test_config_rejects_bad_devices);
    RUN_TEST(test_main_rejects_broken_files);
    RUN_TEST(test_session_rejects_bad_header);
    RUN_TEST(test_session_rejects_bad_device_row);
    RUN_TEST(test_session_unreadable);
    return TEST_SUMMARY("test_sim");
}
