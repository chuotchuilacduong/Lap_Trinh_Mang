/*
 * Unit test cho controller/controller.c.
 *
 * - Nhung truc tiep file nguon (main doi ten thanh controller_main) de goi tung ham menu.
 * - Nhap lieu cua nguoi dung duoc gia lap bang file stdin; ket qua in ra duoc doc lai tu file stdout.
 * - Thiet bi that: chay ban garden_sim (duong dan truyen qua argv[1]) o cac cong rieng cho test.
 * - Server gia (TCP/UDP) dung de tao cac phan hoi bat thuong: sai dinh dang, mat ket noi...
 */
#include "test.h"
#include "net.h"

#define main controller_main
#include "../../controller/controller.c"
#undef main

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <sys/prctl.h>

/* Ham cua libgcov: ghi so lieu do phu truoc khi _exit */
extern void __gcov_dump(void);

#define SIM_SCAN   19801
#define FAKE_UDP   19802
#define EMPTY_UDP  19803
#define P_SEN      17801
#define P_PUMP     17802
#define P_FERT     17803
#define P_LIGHT    17804
#define P_FAKE     17810
#define P_CLOSED   17811
#define BAD_TOKEN  "0000000000000000"

static pid_t sim_pid;
static char out[1 << 16];

/* ===================== Ha tang test ===================== */

static void start_sim(const char *bin){
    int busy = tcp_connect("127.0.0.1", P_LIGHT, 100);
    if (busy >= 0) {
        fprintf(stderr, "Cong test %d dang bi chiem (con garden_sim cu dang chay?)\n", P_LIGHT);
        exit(1);
    }
    write_file("test.conf", "speed 1\nscan_port 19801\n"
                            "sensor SEN-T1 pw1 17801\npump PUMP-T1 pw1 17802\n"
                            "fertilizer FERT-T1 pw1 17803\nlight LIGHT-T1 pw1 17804\n");
    sim_pid = fork();
    if (sim_pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);  // test chet giua chung thi sim cung dung
        int fd = open("/dev/null", O_WRONLY);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        execl(bin, bin, "test.conf", (char *)NULL);
        _exit(127);
    }
    for (int i = 0; i < 250; i++) {
        int fd = tcp_connect("127.0.0.1", P_LIGHT, 100);
        if (fd >= 0) {
            close(fd);
            return;
        }
        usleep(20000);
    }
    fprintf(stderr, "Khong khoi dong duoc %s\n", bin);
    exit(1);
}

static void stop_sim(void){
    kill(sim_pid, SIGTERM);
    waitpid(sim_pid, NULL, 0);
}

/* Gia lap nguoi dung nhap `input`, chay fn, luu toan bo man hinh vao `out` */
static void run_input(const char *input, void (*fn)(void)){
    write_file("stdin.txt", input);
    freopen("stdin.txt", "r", stdin);
    freopen("stdout.txt", "w", stdout);
    fn();
    fflush(stdout);
    read_file("stdout.txt", out, sizeof(out));
}

static void login(CDevice *d){
    char msg[MAX_LINE];
    if (device_call(d, msg, sizeof(msg), "CONNECT %s pw1", g_app_id) == RC_OK) sscanf(msg, "%39s", d->token);
}

static CDevice *add_dev(const char *id, const char *type, int port, const char *token){
    CDevice *d = store_add_device("G1", id, type, "127.0.0.1", port);
    snprintf(d->token, sizeof(d->token), "%s", token);
    return d;
}

/* Vuon G1 voi 4 thiet bi that: 1=SEN, 2=PUMP, 3=FERT, 4=LIGHT */
static void setup_devices(int with_tokens){
    g_ngardens = g_ndevices = 0;
    store_add_garden("G1", "Ha Noi");
    add_dev("SEN-T1", TYPE_SENSOR, P_SEN, "");
    add_dev("PUMP-T1", TYPE_PUMP, P_PUMP, "");
    add_dev("FERT-T1", TYPE_FERTILIZER, P_FERT, "");
    add_dev("LIGHT-T1", TYPE_LIGHT, P_LIGHT, "");
    if (with_tokens)
        for (int i = 0; i < 4; i++) login(&g_devices[i]);
    store_save();
}

/* Server TCP gia: nhan 1 ket noi, doc 1 dong, tra loi `reply` (NULL = dong ngay) */
typedef struct {
    int lfd;
    const char *reply;
} Fake;
static Fake fake;
static pthread_t fake_th;

static void *fake_main(void *p){
    Fake *f = p;
    int c = accept(f->lfd, NULL, NULL);
    StreamBuf sb;
    char line[MAX_LINE];
    sb_init(&sb);
    recv_line(c, &sb, line, sizeof(line), 2000);
    if (f->reply) send_all(c, f->reply, strlen(f->reply));
    close(c);
    return NULL;
}

static void fake_start(const char *reply){
    fake.lfd = tcp_listen(P_FAKE);
    fake.reply = reply;
    pthread_create(&fake_th, NULL, fake_main, &fake);
}

static void fake_stop(void){
    pthread_join(fake_th, NULL);
    close(fake.lfd);
}

/* Thiet bi gia tra loi quet bang cac dong trong udp_replies */
static const char *const *udp_replies;
static void *fake_udp_main(void *p){
    int u = *(int *)p;
    char buf[256];
    struct sockaddr_in from;
    socklen_t flen = sizeof(from);
    struct pollfd pfd = { .fd = u, .events = POLLIN };
    if (poll(&pfd, 1, 3000) > 0 && recvfrom(u, buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen) > 0) {
        for (int i = 0; udp_replies[i]; i++)
            sendto(u, udp_replies[i], strlen(udp_replies[i]), 0, (struct sockaddr *)&from, flen);
    }
    return NULL;
}

/* Quet voi thiet bi gia va noi dung nguoi dung nhap */
static void scan_fake(const char *const *replies, const char *input){
    int u = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(FAKE_UDP), .sin_addr.s_addr = INADDR_ANY };
    bind(u, (struct sockaddr *)&a, sizeof(a));
    pthread_t th;
    udp_replies = replies;
    pthread_create(&th, NULL, fake_udp_main, &u);
    g_scan_port = FAKE_UDP;
    run_input(input, menu_scan);
    pthread_join(th, NULL);
    close(u);
    g_scan_port = SIM_SCAN;
}

/* Cac ham boc de goi qua run_input */
static CDevice *arg_dev;
static int ret_int;
static char ret_buf[128];
static void w_read_line(void){ ret_int = read_line("> ", ret_buf, sizeof(ret_buf)); }
static void w_read_int(void){ ret_int = read_int("> ", 7); }
static void w_read_password(void){ read_password("> ", ret_buf, sizeof(ret_buf)); }
static void w_choose_device(void){ arg_dev = choose_device(); }
static void w_do_connect(void){ ret_int = do_connect(arg_dev); }
static void w_print_results(void){
    print_result(-1, "mat ket noi");
    print_result(RC_OK, "xong");
    print_result(RC_UNAUTHORIZED, "khong in");
    print_result(RC_WRONG_PASSWORD, "sai");
}

/* ===================== Cac bai test ===================== */

static void test_pure_helpers(void){
    CHECK(valid_word("abc"));
    CHECK(!valid_word(""));
    CHECK(!valid_word("a b"));
    CHECK(!valid_word("a|b"));

    char s[] = "id=X power=ON rac times=06:00,17:00";
    KV kv[MAX_KV];
    CHECK_INT(parse_kv(s, kv, MAX_KV), 3);
    CHECK_STR(kv_get(kv, 3, "power"), "ON");
    CHECK_STR(kv_get(kv, 3, "times"), "06:00,17:00");
    CHECK_STR(kv_get(kv, 3, "khong-co"), "?");

    CHECK_STR(label_of(TYPE_PUMP, "vol"), "Luong nuoc moi lan tuoi V (lit)");
    CHECK_STR(label_of(TYPE_FERTILIZER, "vol"), "Luong nuoc hoa phan V (lit)");
    CHECK_STR(label_of(TYPE_LIGHT, "times"), "Lich chieu sang");
    CHECK_STR(label_of(TYPE_PUMP, "la"), "la");
}

static void test_input_helpers(void){
    run_input("   xin chao  \t\n", w_read_line);
    CHECK_STR(ret_buf, "xin chao");
    CHECK_INT(ret_int, 8);
    run_input("\n", w_read_int);
    CHECK_INT(ret_int, 7);                       // bo trong -> mac dinh
    run_input("abc\n", w_read_int);
    CHECK_INT(ret_int, -1);
    run_input("999999999999999999999\n", w_read_int);
    CHECK_INT(ret_int, -1);
    run_input("123456789012345678901234567890123456789012345678901234567890123456789\n", w_read_int);
    CHECK_INT(ret_int, -1);
    run_input(" 42 \n", w_read_int);
    CHECK_INT(ret_int, 42);
    run_input("bimat\n", w_read_password);
    CHECK_STR(ret_buf, "bimat");
    run_input("", w_print_results);
    CHECK_HAS(out, "Loi: mat ket noi");
    CHECK_HAS(out, "Thanh cong: xong");
    CHECK_HAS(out, "That bai (403): sai");
    CHECK(strstr(out, "khong in") == NULL);
}

static void test_eof_exits_program(void){
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        freopen("/dev/null", "r", stdin);
        char buf[8];
        read_line("> ", buf, sizeof(buf));   // EOF -> exit(0)
        _exit(99);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK_INT(WEXITSTATUS(status), 0);
}

static void test_app_id(void){
    char first[32];
    unlink("cdata/app_id");
    CHECK_INT(load_app_id(), 0);
    CHECK(strncmp(g_app_id, "APP-", 4) == 0);
    CHECK_INT(strlen(g_app_id), 12);
    strcpy(first, g_app_id);
    read_file("cdata/app_id", out, sizeof(out));
    CHECK_HAS(out, first);

    g_app_id[0] = '\0';
    CHECK_INT(load_app_id(), 0);             // lan sau doc lai dung ID cu
    CHECK_STR(g_app_id, first);

    strcpy(g_data_dir, "khong_co_thu_muc");
    CHECK_INT(load_app_id(), -1);
    strcpy(g_data_dir, "cdata");
    CHECK_INT(load_app_id(), 0);
    CHECK_STR(g_app_id, first);
}

static void test_app_id_shared_directory(void){
    CHECK_INT(mkdir("shared-app", 0700), 0);
    strcpy(g_data_dir, "shared-app");
    int result[2];
    CHECK_INT(pipe(result), 0);
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        close(result[0]);
        if (load_app_id() < 0 || write(result[1], g_app_id, sizeof(g_app_id)) != sizeof(g_app_id)) _exit(1);
        _exit(0);
    }
    close(result[1]);
    CHECK_INT(load_app_id(), 0);
    char other[sizeof(g_app_id)];
    CHECK_INT(read(result[0], other, sizeof(other)), sizeof(other));
    CHECK_STR(other, g_app_id);
    close(result[0]);
    int status = 0;
    CHECK_INT(waitpid(child, &status, 0), child);
    CHECK_INT(status, 0);
    strcpy(g_data_dir, "cdata");
    CHECK_INT(load_app_id(), 0);
}

static void test_scan(void){
    g_ngardens = g_ndevices = 0;
    g_scan_port = SIM_SCAN;

    // Them SEN vao vuon moi tao, PUMP vao vuon co san; nhap sai vai lan
    run_input("1\n0\nG1\nHa Noi\n2\n1\n9\nabc\n0\n", menu_scan);
    CHECK_HAS(out, "Tim thay 4 thiet bi");
    CHECK_HAS(out, "Chua co vuon nao.");
    CHECK_HAS(out, "Da them SEN-T1 (SENSOR) vao vuon G1");
    CHECK_HAS(out, "Da them PUMP-T1 (PUMP) vao vuon G1");
    CHECK_HAS(out, "So thu tu khong hop le");
    CHECK_INT(g_ndevices, 2);
    CHECK_INT(store_find_device("PUMP-T1")->port, P_PUMP);

    // Thiet bi da biet nhung doi cong -> tu cap nhat dia chi
    store_find_device("SEN-T1")->port = 1;
    run_input("0\n", menu_scan);
    CHECK_INT(store_find_device("SEN-T1")->port, P_SEN);
    CHECK_HAS(out, "(moi)");

    // Chon vuon khong hop le -> khong them
    run_input("3\n7\n0\n", menu_scan);
    CHECK_INT(g_ndevices, 2);

    // Danh sach thiet bi day
    int saved = g_ndevices;
    for (int i = g_ndevices; i < MAX_CDEVICES; i++) {
        char id[16];
        snprintf(id, sizeof(id), "D%d", i);
        store_add_device("G1", id, "PUMP", "127.0.0.1", 1);
    }
    run_input("3\n1\n0\n", menu_scan);
    CHECK_HAS(out, "Danh sach thiet bi da day");
    g_ndevices = saved;

    // Khong co thiet bi nao tra loi
    g_scan_port = EMPTY_UDP;
    run_input("", menu_scan);
    CHECK_HAS(out, "Khong tim thay thiet bi nao");

    // Khong gui duoc goi tin quet (perror in ra stderr): dung truoc khi cho phan hoi
    g_scan_port = 0;
    run_input("", menu_scan);
    CHECK(strstr(out, "Dang quet thiet bi") == NULL);

    // Phan hoi rac va trung lap bi bo qua
    const char *replies[] = { "RAC\r\n", "DEVICE X1 PUMP 1 ON\r\n", "DEVICE X1 PUMP 1 ON\r\n", NULL };
    scan_fake(replies, "0\n");
    CHECK_HAS(out, "Tim thay 1 thiet bi");
}

static void test_scan_server_gardens(void){
    g_ngardens = g_ndevices = 0;
    store_add_garden("CuaToi", "");
    const char *replies[] = { "DEVICE Y1 PUMP 1 ON VuonBan\r\n", "DEVICE Y2 LIGHT 2 ON VuonBan\r\n",
                              "DEVICE Y3 LIGHT 3 ON -\r\n", NULL };
    // Y1: Enter = vuon cua server; Y2: chon vuon khac; Y3: server khong dat ten vuon
    scan_fake(replies, "1\n\n2\n0\n1\n3\n1\n0\n");
    CHECK_HAS(out, "Thiet bi thuoc vuon VuonBan tren server");
    CHECK_STR(store_find_device("Y1")->garden, "VuonBan");
    CHECK_STR(store_find_device("Y2")->garden, "CuaToi");
    CHECK_STR(store_find_device("Y3")->garden, "CuaToi");
    CHECK_INT(g_ngardens, 2);

    // Vuon cung ten, dia chi moi -> tu cap nhat. Vuon khac ten -> co the la thiet bi khac trung ID
    const char *moved[] = { "DEVICE Y1 PUMP 11 ON VuonBan\r\n", "DEVICE Y2 LIGHT 12 ON VuonBan\r\n", NULL };
    scan_fake(moved, "0\n");
    CHECK_INT(store_find_device("Y1")->port, 11);
    CHECK_INT(store_find_device("Y2")->port, 2);
    CHECK_HAS(out, "Trung ID voi 127.0.0.1:2 da luu trong vuon CuaToi");

    // 2 may cung tra loi 1 ID: hien ca hai, khong tu doi dia chi
    const char *twice[] = { "DEVICE Y1 PUMP 21 ON VuonBan\r\n", "DEVICE Y1 PUMP 22 ON VuonBan\r\n", NULL };
    scan_fake(twice, "0\n");
    CHECK_HAS(out, "Tim thay 2 thiet bi");
    CHECK_INT(store_find_device("Y1")->port, 11);
    scan_fake(twice, "2\n\n0\n");                        // nguoi dung tu chon
    CHECK_INT(store_find_device("Y1")->port, 22);

    // Danh sach vuon day
    while (g_ngardens < MAX_GARDENS) {
        char name[16];
        snprintf(name, sizeof(name), "V%d", g_ngardens);
        store_add_garden(name, "");
    }
    const char *extra[] = { "DEVICE Y9 PUMP 1 ON VuonThua\r\n", NULL };
    scan_fake(extra, "1\n\n0\n");
    CHECK_HAS(out, "Danh sach vuon da day");
    CHECK(store_find_device("Y9") == NULL);
}

static void test_choose_device(void){
    g_ngardens = g_ndevices = 0;
    run_input("", w_choose_device);
    CHECK(arg_dev == NULL);
    CHECK_HAS(out, "Chua co thiet bi nao");

    setup_devices(0);
    run_input("9\n", w_choose_device);
    CHECK(arg_dev == NULL);
    run_input("2\n", w_choose_device);
    CHECK(arg_dev == &g_devices[1]);
}

static void test_connect(void){
    setup_devices(0);
    run_input("2\nco dau cach\n", menu_connect);
    CHECK_HAS(out, "Mat khau khong hop le");
    run_input("2\nsai\n", menu_connect);
    CHECK_HAS(out, "That bai (403)");
    CHECK_STR(g_devices[1].token, "");
    run_input("2\npw1\n", menu_connect);
    CHECK_HAS(out, "Ket noi thanh cong toi PUMP-T1 (PUMP)");
    CHECK_INT(strlen(g_devices[1].token), TOKEN_LEN);
    run_input("0\n", menu_connect);

    // Token duoc luu xuong file
    read_file("cdata/gardens.txt", out, sizeof(out));
    CHECK_HAS(out, g_devices[1].token);

    // Thiet bi khong ton tai
    arg_dev = add_dev("DEAD-1", TYPE_PUMP, P_CLOSED, "");
    run_input("pw1\n", w_do_connect);
    CHECK_INT(ret_int, -1);
    CHECK_HAS(out, "Khong ket noi duoc toi thiet bi DEAD-1");

    // Dia chi da bi thiet bi khac chiem
    arg_dev = add_dev("GIA-MAO", TYPE_PUMP, P_PUMP, "");
    run_input("pw1\n", w_do_connect);
    CHECK_HAS(out, "Canh bao: dia chi nay hien la thiet bi PUMP-T1");
    CHECK_STR(arg_dev->token, "");

    // Phan hoi sai dinh dang / mat ket noi giua chung
    arg_dev = add_dev("FAKE-1", TYPE_PUMP, P_FAKE, "");
    fake_start("200 chi-co-token\r\n");
    run_input("pw1\n", w_do_connect);
    fake_stop();
    CHECK_HAS(out, "Phan hoi khong hop le");
    fake_start(NULL);
    run_input("pw1\n", w_do_connect);
    fake_stop();
    CHECK_HAS(out, "Mat ket noi hoac thiet bi khong phan hoi");
}

static void test_auto_connect_and_unauthorized(void){
    setup_devices(0);
    run_input("1\nsai\n", menu_info);            // chua co token -> hoi mat khau
    CHECK_HAS(out, "chua duoc xac thuc");
    CHECK_HAS(out, "That bai (403)");
    run_input("1\npw1\n", menu_info);
    CHECK_HAS(out, "Ket noi thanh cong");
    CHECK_HAS(out, "Chu ky ghi nhan T (phut)");

    strcpy(g_devices[0].token, BAD_TOKEN);
    run_input("1\n", menu_info);
    CHECK_HAS(out, "Token khong con hieu luc");
    CHECK_STR(g_devices[0].token, "");
}

static void test_change_password(void){
    setup_devices(1);
    run_input("2\n\nmoi\nmoi\n", menu_change_password);
    CHECK_HAS(out, "khong duoc rong");
    run_input("2\npw1\nmot\nhai\n", menu_change_password);
    CHECK_HAS(out, "khong khop");
    run_input("2\nsai\nmoi\nmoi\n", menu_change_password);
    CHECK_HAS(out, "That bai (403)");
    run_input("2\npw1\nmoi\nmoi\n", menu_change_password);
    CHECK_HAS(out, "Doi mat khau thanh cong");
    run_input("2\nmoi\npw1\npw1\n", menu_change_password);   // tra lai mat khau cu
    CHECK_HAS(out, "Doi mat khau thanh cong");
    run_input("0\n", menu_change_password);
}

static void test_power(void){
    setup_devices(1);
    run_input("2\n2\n", menu_power);
    CHECK_HAS(out, "Thiet bi da TAT");
    run_input("2\n1\n", menu_power);
    CHECK_HAS(out, "Thiet bi da BAT");
    run_input("2\n7\n", menu_power);
    CHECK(strstr(out, "Thiet bi da") == NULL);
    run_input("0\n", menu_power);
}

static void test_set_params(void){
    setup_devices(1);
    run_input("2\n2\n", menu_set_params);
    CHECK_HAS(out, "Da khoi tao thong so mac dinh");
    run_input("2\n7\n", menu_set_params);
    CHECK(strstr(out, "Thanh cong") == NULL);

    run_input("2\n1\n25\n\n\n06:00 07:00\n", menu_set_params);
    CHECK_HAS(out, "Nguong do am toi thieu Hmin (%) (0-100) [30]");
    CHECK_HAS(out, "khong duoc chua dau cach");
    CHECK_HAS(out, "Da cap nhat 1 thong so");
    run_input("2\n1\n\n\n\n\n", menu_set_params);
    CHECK_HAS(out, "Khong co thay doi");
    run_input("2\n1\n99\n\n\n\n", menu_set_params);
    CHECK_HAS(out, "That bai (400)");

    run_input("4\n1\n150\n19:00-23:00\n", menu_set_params);
    CHECK_HAS(out, "Da cap nhat 2 thong so");
    run_input("1\n1\n15\n", menu_set_params);
    CHECK_HAS(out, "Da cap nhat 1 thong so");
    run_input("3\n1\n\n\n\n3\n\n", menu_set_params);
    CHECK_HAS(out, "Nong do phan bon C (g/lit)");

    strcpy(g_devices[1].token, BAD_TOKEN);
    run_input("2\n1\n", menu_set_params);
    CHECK_HAS(out, "Token khong con hieu luc");
    run_input("0\n", menu_set_params);

    // Tra thong so ve mac dinh cho cac test sau
    setup_devices(1);
    for (int i = 1; i <= 4; i++) {
        char input[16];
        snprintf(input, sizeof(input), "%d\n2\n", i);
        run_input(input, menu_set_params);
    }
}

static void test_direct_control(void){
    setup_devices(1);
    run_input("1\n", menu_direct_control);
    CHECK_HAS(out, "Do am=");
    run_input("2\n3\n", menu_direct_control);
    CHECK_HAS(out, "Da tuoi 3.0 lit");
    run_input("2\n\n", menu_direct_control);
    CHECK_HAS(out, "Da tuoi 10.0 lit");
    run_input("2\n1 2\n", menu_direct_control);
    CHECK_HAS(out, "Gia tri khong hop le");
    run_input("3\n\n", menu_direct_control);
    CHECK_HAS(out, "Da bon 10.0 g phan");
    run_input("4\n\n", menu_direct_control);
    CHECK(strstr(out, "Den dang") == NULL);
    run_input("4\n10\n", menu_direct_control);
    CHECK_HAS(out, "Den dang BAT");
    run_input("4\n0\n", menu_direct_control);
    run_input("0\n", menu_direct_control);
}

static void test_info(void){
    setup_devices(1);
    run_input("2\n", menu_info);
    CHECK_HAS(out, "Thong tin thiet bi PUMP-T1 (vuon G1)");
    CHECK_HAS(out, "Nguong do am toi thieu Hmin");
    run_input("3\n", menu_info);
    CHECK_HAS(out, "Tong phan da bon (g)");
    run_input("4\n", menu_info);
    CHECK_HAS(out, "Cong suat den P (W)");
    run_input("0\n", menu_info);
}

static void test_log(void){
    setup_devices(1);
    run_input("2\n3\n", menu_log);
    CHECK_HAS(out, "3 dong log gan nhat cua PUMP-T1");
    run_input("2\n\n", menu_log);
    CHECK_HAS(out, "dong log gan nhat");
    run_input("2\n-3\n", menu_log);
    CHECK_HAS(out, "ket noi thanh cong");
    run_input("0\n", menu_log);

    strcpy(g_devices[1].token, BAD_TOKEN);
    run_input("2\n5\n", menu_log);
    CHECK_HAS(out, "Token khong con hieu luc");

    add_dev("DEAD-2", TYPE_PUMP, P_CLOSED, "tok");            // so 5
    run_input("5\n5\n", menu_log);
    CHECK_HAS(out, "Khong ket noi duoc");

    add_dev("FAKE-2", TYPE_PUMP, P_FAKE, "tok");              // so 6
    fake_start("210 3\r\nmot dong\r\n");
    run_input("6\n5\n", menu_log);
    fake_stop();
    CHECK_HAS(out, "mot dong");
    CHECK_HAS(out, "mat ket noi khi dang doc log");
    fake_start("500 loi\r\n");
    run_input("6\n5\n", menu_log);
    fake_stop();
    CHECK_HAS(out, "That bai (500): loi");
}

static void test_show_garden(void){
    setup_devices(1);
    char pump_token[40];
    strcpy(pump_token, g_devices[1].token);
    add_dev("OTHER-1", "OTHER", P_PUMP, pump_token);         // loai la -> chi in nguon
    add_dev("DEAD-3", TYPE_PUMP, P_CLOSED, "tok");
    add_dev("NOAUTH-1", TYPE_PUMP, P_PUMP, BAD_TOKEN);
    add_dev("NEW-1", TYPE_SENSOR, P_SEN, "");

    run_input("3\n1\n0\n", menu_gardens);
    CHECK_HAS(out, "=== Vuon G1 (Ha Noi) ===");
    CHECK_HAS(out, "N/P/K");
    CHECK_HAS(out, "Hmin/Hmax 30/70");
    CHECK_HAS(out, "da bon");
    CHECK_HAS(out, "lich 18:00-22:00");
    CHECK_HAS(out, "khong lay duoc thong tin");
    CHECK_HAS(out, "Token khong con hieu luc");
    CHECK_HAS(out, "chua ket noi");
}

static void test_garden_menu(void){
    setup_devices(1);
    run_input("1\n"                        // danh sach
              "2\nG2\nHue\n"               // tao G2
              "2\nco dau cach\n"           // ten sai
              "2\nG9\nx|y\n"               // mo ta sai
              "2\nG2\nx\n"                 // trung ten
              "3\n2\n"                     // xem G2: trong
              "3\n9\n"                     // vuon khong ton tai
              "4\n1\n2\n"                  // chuyen SEN-T1 sang G2
              "4\n0\n"
              "4\n1\n9\n"
              "5\n4\n"                     // xoa LIGHT-T1
              "5\n0\n"
              "6\n2\nn\n"                  // khong xoa G2
              "7\n2\nG3\nDa Lat\n"         // doi ten G2 -> G3
              "7\n1\nG3\n\n"               // trung ten
              "7\n1\nco dau\n\n"
              "7\n1\n\nx|y\n"
              "7\n1\n\n\n"                 // khong doi gi
              "7\n9\n"
              "6\n2\ny\n"                  // xoa G3 cung SEN-T1
              "6\n0\n"
              "42\nabc\n0\n", menu_gardens);
    CHECK_HAS(out, "Da tao vuon G2");
    CHECK_HAS(out, "Ten vuon khong hop le");
    CHECK_HAS(out, "Mo ta khong duoc chua ky tu");
    CHECK_HAS(out, "Vuon da ton tai");
    CHECK_HAS(out, "Vuon chua co thiet bi.");
    CHECK_HAS(out, "Da chuyen SEN-T1 sang vuon G2");
    CHECK_HAS(out, "Da xoa thiet bi LIGHT-T1 khoi vuon G1");
    CHECK_HAS(out, "Da cap nhat vuon G3 (Da Lat), giu nguyen 1 thiet bi");
    CHECK_HAS(out, "Khong the sua: ten trung");
    CHECK_HAS(out, "Da cap nhat vuon G1 (Ha Noi)");
    CHECK_HAS(out, "Da xoa vuon G3");
    CHECK_HAS(out, "Lua chon khong hop le");
    CHECK_INT(g_ngardens, 1);
    CHECK(store_find_device("SEN-T1") == NULL);
    CHECK(store_find_device("LIGHT-T1") == NULL);
    CHECK_INT(g_ndevices, 2);

    g_ngardens = g_ndevices = 0;
    run_input("1\n0\n", menu_gardens);
    CHECK_HAS(out, "Chua co vuon nao.");
}

static void test_edit_garden_save_fails(void){
    if (geteuid() == 0) return;                               // root van ghi duoc file chi doc
    setup_devices(0);
    chmod("cdata/gardens.txt", 0444);
    run_input("7\n1\nG1\nVi tri moi\n0\n", menu_gardens);
    chmod("cdata/gardens.txt", 0644);
    CHECK_HAS(out, "khong luu duoc ra file");
}

static void test_garden_resources(void){
    setup_devices(1);
    char pump_token[40];
    strcpy(pump_token, g_devices[1].token);
    add_dev("GIA-MAO", TYPE_PUMP, P_PUMP, pump_token);       // INFO tra ve ID khac
    add_dev("FAKE-3", TYPE_PUMP, P_FAKE, "tok");              // INFO thieu total_water
    add_dev("DEAD-4", TYPE_FERTILIZER, P_CLOSED, "tok");      // khong ket noi duoc
    add_dev("NEW-2", TYPE_LIGHT, P_LIGHT, "");                // chua xac thuc
    store_add_garden("G2", "Hue");
    store_add_device("G2", "SEN-X", TYPE_SENSOR, "127.0.0.1", P_SEN);
    store_add_device("G2", "PUMP-X", TYPE_PUMP, "127.0.0.1", P_PUMP);
    store_add_garden("G3", "trong");

    fake_start("200 id=FAKE-3 type=PUMP power=ON\r\n");
    run_input("8\n1\n8\n2\n8\n3\n8\n9\n0\n", menu_gardens);
    fake_stop();
    CHECK_HAS(out, "THONG KE TAI NGUYEN VUON G1 (Ha Noi)");
    CHECK_HAS(out, "GIA-MAO: phan hoi khong khop ID/loai thiet bi");
    CHECK_HAS(out, "FAKE-3: thieu hoac sai chi so total_water");
    CHECK_HAS(out, "DEAD-4: khong lay duoc du lieu (-1)");
    CHECK_HAS(out, "NEW-2: chua xac thuc");
    CHECK_HAS(out, "Doc duoc thong tin: 5/8 thiet bi.");
    CHECK_HAS(out, "lit (1/3 thiet bi) - CHUA DAY DU");
    CHECK_HAS(out, "g (1/2 thiet bi) - CHUA DAY DU");
    CHECK_HAS(out, "Wh (1/2 thiet bi) - CHUA DAY DU");
    // Vuon G2: chi co thiet bi chua xac thuc, khong co may bon phan / den
    CHECK_HAS(out, "chua co du lieu (0/1 thiet bi)");
    CHECK_HAS(out, "khong co thiet bi.");
    CHECK_HAS(out, "Vuon chua co thiet bi.");

    // Moi thiet bi deu doc duoc -> khong canh bao thieu
    setup_devices(1);
    run_input("8\n1\n0\n", menu_gardens);
    CHECK_HAS(out, "Doc duoc thong tin: 4/4 thiet bi.");
    CHECK(strstr(out, "CHUA DAY DU") == NULL);
}

static void test_garden_power(void){
    setup_devices(1);
    char pump_token[40], msg[MAX_LINE];
    strcpy(pump_token, g_devices[1].token);
    add_dev("NEW-3", TYPE_SENSOR, P_SEN, "");                 // bo qua: chua xac thuc
    add_dev("DEAD-5", TYPE_PUMP, P_CLOSED, "tok");            // that bai: khong ket noi duoc
    add_dev("GIA-MAO2", TYPE_PUMP, P_PUMP, pump_token);       // that bai: sai ID
    store_add_garden("G2", "trong");

    run_input("9\n1\n0\n"                  // huy
              "9\n1\n5\n"                  // lua chon sai
              "9\n1\n2\nn\n"               // khong xac nhan
              "9\n2\n"                     // vuon trong
              "9\n1\n2\ny\n"               // tat ca vuon
              "0\n", menu_gardens);
    CHECK_HAS(out, "Lua chon khong hop le.");
    CHECK_HAS(out, "Da huy bat/tat vuon, khong gui lenh.");
    CHECK_HAS(out, "Vuon chua co thiet bi.");
    CHECK_HAS(out, "NEW-3: bo qua, chua xac thuc.");
    CHECK_HAS(out, "DEAD-5: that bai (-1)");
    CHECK_HAS(out, "GIA-MAO2: that bai, phan hoi khong khop ID/loai thiet bi.");
    CHECK_HAS(out, "Ket qua vuon G1: 4 thanh cong, 2 that bai, 1 bo qua / 7 thiet bi.");
    CHECK_INT(device_call(&g_devices[1], msg, sizeof(msg), "INFO %s", pump_token), RC_OK);
    CHECK_HAS(msg, "power=OFF");

    run_input("9\n1\n1\ny\n0\n", menu_gardens);
    CHECK_HAS(out, "Khi bat, cac co che tu dong va lich da luu se hoat dong tro lai.");
    CHECK_HAS(out, "PUMP-T1: thanh cong ON.");
    CHECK_INT(device_call(&g_devices[1], msg, sizeof(msg), "INFO %s", pump_token), RC_OK);
    CHECK_HAS(msg, "power=ON");
}

static void test_clear_schedule(void){
    char msg[MAX_LINE];
    setup_devices(1);
    run_input("1\n3\n", menu_set_params);
    CHECK_HAS(out, "Chi bom tuoi va den quang hop co lich de xoa.");
    run_input("2\n3\nn\n", menu_set_params);
    CHECK_HAS(out, "Da huy xoa lich.");
    run_input("2\n3\ny\n", menu_set_params);
    CHECK_HAS(out, "Bom van tuoi tu dong khi do am duoi Hmin");
    device_call(&g_devices[1], msg, sizeof(msg), "INFO %s", g_devices[1].token);
    CHECK_HAS(msg, "times=none");
    run_input("4\n3\nY\n", menu_set_params);
    CHECK_HAS(out, "Thanh cong");
    CHECK(strstr(out, "Bom van tuoi") == NULL);
    device_call(&g_devices[3], msg, sizeof(msg), "INFO %s", g_devices[3].token);
    CHECK_HAS(msg, "times=none");

    // Tra lich mac dinh cho cac test sau
    run_input("2\n2\n", menu_set_params);
    run_input("4\n2\n", menu_set_params);
}

static void w_main_bad_args(void){
    char *argv[] = { "controller", "-x", "1" };
    ret_int = controller_main(3, argv);
}

static void w_main_full(void){
    char *argv[] = { "controller", "-b", "127.0.0.1", "-p", "19801", "-d", "cdata2" };
    ret_int = controller_main(7, argv);
}

static void test_main(void){
    run_input("", w_main_bad_args);
    CHECK_INT(ret_int, 1);

    // Di qua tat ca muc menu chinh voi danh sach thiet bi rong
    run_input("1\n0\n" "2\n0\n\n" "3\n\n" "4\n\n" "5\n\n" "6\n\n" "7\n\n" "8\n\n" "9\n\n" "42\n" "0\n", w_main_full);
    CHECK_INT(ret_int, 0);
    CHECK_HAS(out, "DIEU KHIEN VUON CAY TU DONG");
    CHECK_HAS(out, "Tim thay 4 thiet bi");
    CHECK_HAS(out, "Lua chon khong hop le");
    CHECK_STR(g_bcast, "127.0.0.1");
    CHECK_STR(g_data_dir, "cdata2");
}

/* ===================== Du lieu sai va tinh huong hiem ===================== */

static void w_save(void){ ret_int = save_store_checked(); }
static void w_table(void){ print_device_table("G2"); }

static void test_save_messages(void){
    setup_devices(0);
    write_file("cdata/gardens.txt", "G|Khac|do controller khac ghi\n");
    run_input("", w_save);
    CHECK_INT(ret_int, -1);
    CHECK_HAS(out, "da duoc controller khac thay doi");

    CHECK_INT(store_load("cdata/gardens.txt"), 0);
    int lock = open("cdata/gardens.txt.lock", O_RDWR);
    CHECK_INT(flock(lock, LOCK_EX | LOCK_NB), 0);
    run_input("", w_save);
    CHECK_INT(ret_int, -1);
    CHECK_HAS(out, "controller khac dang ghi du lieu");
    close(lock);
    run_input("", w_save);
    CHECK_INT(ret_int, 0);
}

static void test_input_edges(void){
    run_input("42", w_read_int);                                // het file, khong xuong dong
    CHECK_INT(ret_int, 42);
    run_input("3000000000\n", w_read_int);
    CHECK_INT(ret_int, -1);
    run_input("-3000000000\n", w_read_int);
    CHECK_INT(ret_int, -1);

    char text[200];
    memset(text, 'a', sizeof(text));
    strcpy(text + sizeof(ret_buf) - 1, "\r\n");                 // vua day bo dem, xuong dong kieu Windows
    run_input(text, w_read_line);
    CHECK_INT(ret_int, sizeof(ret_buf) - 1);
    memset(text, 'a', sizeof(text));
    text[sizeof(text) - 1] = '\0';                              // qua dai va het file
    run_input(text, w_read_line);
    CHECK_INT(ret_int, -1);
    CHECK_HAS(out, "Du lieu nhap qua dai");

    char s[] = "a=1 b=2 c=3";
    KV kv[2];
    CHECK_INT(parse_kv(s, kv, 2), 2);
    CHECK_STR(kv_get(kv, 2, "c"), "?");
}

static void test_app_id_files(void){
    char id[32];
    CHECK_INT(mkdir("app-a", 0700), 0);
    write_file("app-a/app_id", "");                             // file rong -> sinh ID moi
    CHECK_INT(app_id_load("app-a", id, sizeof(id)), 0);
    CHECK_INT(strlen(id), 12);
    CHECK_INT(mkdir("app-b", 0700), 0);
    CHECK_INT(mkdir("app-b/app_id", 0700), 0);                  // doc loi
    CHECK_INT(app_id_load("app-b", id, sizeof(id)), -1);
    CHECK_INT(mkdir("app-c", 0700), 0);
    CHECK_INT(symlink("app_id", "app-c/app_id"), 0);            // khong mo duoc
    CHECK_INT(app_id_load("app-c", id, sizeof(id)), -1);
}

static void test_scan_odd_replies(void){
    g_ngardens = g_ndevices = 0;
    store_add_garden("G1", "");
    store_add_device("G1", "Z1", "PUMP", "127.0.0.9", 1);
    const char *replies[] = { "", "DEVICE Z1 PUMP 1 ON\r\n", "DEVICE Z2 PUMP 2 ON a|b\r\n", NULL };
    scan_fake(replies, "0\n");
    CHECK_HAS(out, "Tim thay 2 thiet bi");
    CHECK(strstr(out, "a|b") == NULL);                          // ten vuon sai khong duoc dung
    CHECK_STR(store_find_device("Z1")->ip, "127.0.0.1");        // doi IP, cong giu nguyen

    // Nhieu thiet bi hon suc chua cua danh sach quet
    static char lines[MAX_FOUND + 5][40];
    const char *many[MAX_FOUND + 6] = { NULL };
    for (int i = 0; i < MAX_FOUND + 5; i++) {
        snprintf(lines[i], sizeof(lines[i]), "DEVICE M%d PUMP %d ON\r\n", i, i + 1);
        many[i] = lines[i];
    }
    scan_fake(many, "0\n");
    CHECK_HAS(out, "Tim thay 64 thiet bi");
}

static void test_menu_input_edges(void){
    char input[2600], longtext[1101];
    memset(longtext, 'x', sizeof(longtext) - 1);
    longtext[sizeof(longtext) - 1] = '\0';

    setup_devices(1);
    store_add_garden("G2", "Hue");
    store_add_device("G2", "PUMP-G2", TYPE_PUMP, "127.0.0.1", P_CLOSED);
    run_input("", w_table);                                     // chi in thiet bi cua G2
    CHECK_HAS(out, "PUMP-G2");
    CHECK(strstr(out, "SEN-T1") == NULL);

    snprintf(input, sizeof(input), "2\nG5\n%.100s\n" "7\n1\n%s\n" "7\n1\nG1\n%s\n0\n", longtext, longtext, longtext);
    run_input(input, menu_gardens);
    CHECK_HAS(out, "Du lieu nhap qua dai");
    CHECK(store_find_garden("G5") == NULL);
    CHECK_STR(store_find_garden("G1")->location, "Ha Noi");

    run_input("3\n1\n" "9\n1\n1\nY\n" "9\n9\n" "6\n2\nY\n" "0\n", menu_gardens);
    CHECK_HAS(out, "=== Vuon G1 (Ha Noi) ===");
    CHECK(strstr(out, "PUMP-G2") == NULL);                      // thiet bi cua vuon khac khong bi dong toi
    CHECK_HAS(out, "Ket qua vuon G1: 4 thanh cong, 0 that bai, 0 bo qua / 4 thiet bi.");
    CHECK_HAS(out, "Da xoa vuon G2");
    CHECK(store_find_device("PUMP-G2") == NULL);

    snprintf(input, sizeof(input), "2\n%.50s\n", longtext);
    run_input(input, menu_direct_control);
    CHECK_HAS(out, "Du lieu nhap qua dai");
    CHECK(strstr(out, "Da tuoi") == NULL);
    snprintf(input, sizeof(input), "3\n%.50s\n", longtext);
    run_input(input, menu_direct_control);
    CHECK(strstr(out, "Da bon") == NULL);

    run_input("2\npw1\n\n\n", menu_change_password);            // mat khau moi rong
    CHECK_HAS(out, "khong duoc rong");
    strcpy(g_devices[1].token, BAD_TOKEN);
    run_input("2\n3\ny\n", menu_set_params);
    CHECK_HAS(out, "Token khong con hieu luc");
    CHECK(strstr(out, "Bom van tuoi") == NULL);
}

static void test_bad_resource_replies(void){
    const char *value[] = { "abc", "5x", "1e999", "nan", "inf", "-1" };
    for (size_t i = 0; i < sizeof(value) / sizeof(value[0]); i++) {
        g_ngardens = g_ndevices = 0;
        store_add_garden("G1", "");
        add_dev("FAKE-5", TYPE_PUMP, P_FAKE, "tok");
        char reply[128];
        snprintf(reply, sizeof(reply), "200 id=FAKE-5 type=PUMP total_water=%s\r\n", value[i]);
        fake_start(reply);
        run_input("8\n1\n0\n", menu_gardens);
        fake_stop();
        CHECK_HAS(out, "FAKE-5: thieu hoac sai chi so total_water");
    }
    // Dung ID nhung khac loai thiet bi
    fake_start("200 id=FAKE-5 type=LIGHT\r\n");
    run_input("8\n1\n0\n", menu_gardens);
    fake_stop();
    CHECK_HAS(out, "FAKE-5: phan hoi khong khop ID/loai thiet bi");
    fake_start("200 id=FAKE-5 type=LIGHT\r\n");
    run_input("9\n1\n2\ny\n0\n", menu_gardens);
    fake_stop();
    CHECK_HAS(out, "FAKE-5: that bai, phan hoi khong khop ID/loai thiet bi.");

    char msg[MAX_LINE];
    fake_start("200\r\n");                                      // chi co ma, khong co noi dung
    CHECK_INT(device_call(&g_devices[0], msg, sizeof(msg), "INFO tok"), RC_OK);
    fake_stop();
    CHECK_STR(msg, "");
}

static void w_main_dir(void){
    char *argv[] = { "controller", "-d", ret_buf };
    ret_int = controller_main(3, argv);
}

static void test_main_unusable_data(void){
    strcpy(ret_buf, "khong_co/con");                            // khong tao duoc thu muc
    run_input("", w_main_dir);
    CHECK_INT(ret_int, 1);
    write_file("la_file", "x");
    strcpy(ret_buf, "la_file");
    run_input("", w_main_dir);
    CHECK_INT(ret_int, 1);
    mkdir("cdata3", 0700);
    mkdir("cdata3/gardens.txt", 0700);                          // danh sach vuon khong doc duoc
    strcpy(ret_buf, "cdata3");
    run_input("", w_main_dir);
    CHECK_INT(ret_int, 1);
}

static pid_t main_pid;
static int tests_done = 0;

/* controller goi exit(0) khi het du lieu nhap: neu xay ra giua chung thi test da sai kich ban,
   phai bao THAT BAI thay vi de chuong trinh ket thuc "thanh cong" */
static void check_unexpected_exit(void){
    if (getpid() != main_pid || tests_done) return;
    fprintf(stderr, "  [FAIL] %s: chuong trinh thoat giua chung (kich ban nhap lieu thieu dong?)\n", t_current);
    stop_sim();
    __gcov_dump();
    _exit(1);
}

int main(int argc, char *argv[]){
    if (argc < 2) {
        fprintf(stderr, "Cach dung: %s <duong_dan_garden_sim>\n", argv[0]);
        return 1;
    }
    fprintf(stderr, "== test_controller ==\n");
    signal(SIGPIPE, SIG_IGN);
    start_sim(argv[1]);
    main_pid = getpid();
    atexit(check_unexpected_exit);
    freopen("/dev/null", "w", stdout);

    mkdir("cdata", 0755);
    strcpy(g_data_dir, "cdata");
    strcpy(g_bcast, "127.0.0.1");
    g_scan_port = SIM_SCAN;
    load_app_id();
    store_load("cdata/gardens.txt");

    RUN_TEST(test_pure_helpers);
    RUN_TEST(test_input_helpers);
    RUN_TEST(test_eof_exits_program);
    RUN_TEST(test_app_id);
    RUN_TEST(test_app_id_shared_directory);
    RUN_TEST(test_scan);
    RUN_TEST(test_scan_server_gardens);
    RUN_TEST(test_choose_device);
    RUN_TEST(test_connect);
    RUN_TEST(test_auto_connect_and_unauthorized);
    RUN_TEST(test_change_password);
    RUN_TEST(test_power);
    RUN_TEST(test_set_params);
    RUN_TEST(test_direct_control);
    RUN_TEST(test_info);
    RUN_TEST(test_log);
    RUN_TEST(test_show_garden);
    RUN_TEST(test_garden_menu);
    RUN_TEST(test_edit_garden_save_fails);
    RUN_TEST(test_garden_resources);
    RUN_TEST(test_garden_power);
    RUN_TEST(test_clear_schedule);
    RUN_TEST(test_save_messages);
    RUN_TEST(test_input_edges);
    RUN_TEST(test_app_id_files);
    RUN_TEST(test_scan_odd_replies);
    RUN_TEST(test_menu_input_edges);
    RUN_TEST(test_bad_resource_replies);
    RUN_TEST(test_main);
    RUN_TEST(test_main_unusable_data);

    tests_done = 1;
    stop_sim();
    return TEST_SUMMARY("test_controller");
}
