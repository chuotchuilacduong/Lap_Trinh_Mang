/* Unit test cho controller/garden_store.c: luu tru vuon va thiet bi */
#include "test.h"
#include "garden_store.h"
#include "atomic_file.h"
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>

static void reset(void){
    g_ngardens = 0;
    g_ndevices = 0;
}

static void test_load_missing_file(void){
    reset();
    CHECK_INT(store_load("khong_ton_tai.txt"), -1);
    CHECK_INT(g_ngardens, 0);
}

static void test_gardens(void){
    reset();
    CHECK(store_add_garden("A", "Ha Noi") != NULL);
    CHECK(store_add_garden("B", "") != NULL);
    CHECK(store_add_garden("A", "trung") == NULL);
    CHECK_STR(store_find_garden("A")->location, "Ha Noi");
    CHECK(store_find_garden("Z") == NULL);

    for (int i = g_ngardens; i < MAX_GARDENS; i++) {
        char name[16];
        snprintf(name, sizeof(name), "G%d", i);
        CHECK(store_add_garden(name, "") != NULL);
    }
    CHECK(store_add_garden("Full", "") == NULL);
}

static void test_devices(void){
    reset();
    store_add_garden("A", "");
    CDevice *d = store_add_device("A", "PUMP-1", "PUMP", "127.0.0.1", 7002);
    CHECK(d != NULL);
    strcpy(d->token, "abc");
    store_add_device("A", "SEN-1", "SENSOR", "127.0.0.1", 7001);
    CHECK_INT(store_count_devices("A"), 2);
    CHECK_INT(store_count_devices("B"), 0);

    // Them lai cung ID: cap nhat dia chi, giu token
    CDevice *again = store_add_device("B", "PUMP-1", "PUMP", "10.0.0.2", 8000);
    CHECK(again == d);
    CHECK_STR(again->ip, "10.0.0.2");
    CHECK_INT(again->port, 8000);
    CHECK_STR(again->token, "abc");
    CHECK_INT(g_ndevices, 2);

    store_remove_device(store_find_device("PUMP-1"));
    CHECK(store_find_device("PUMP-1") == NULL);
    CHECK(store_find_device("SEN-1") != NULL);
    CHECK_INT(g_ndevices, 1);

    for (int i = g_ndevices; i < MAX_CDEVICES; i++) {
        char id[16];
        snprintf(id, sizeof(id), "D%d", i);
        CHECK(store_add_device("A", id, "PUMP", "127.0.0.1", 1) != NULL);
    }
    CHECK(store_add_device("A", "Full", "PUMP", "127.0.0.1", 1) == NULL);
}

static void test_remove_garden_with_devices(void){
    reset();
    store_add_garden("A", "");
    store_add_garden("B", "");
    store_add_device("A", "X1", "PUMP", "127.0.0.1", 1);
    store_add_device("B", "X2", "PUMP", "127.0.0.1", 1);
    store_add_device("A", "X3", "LIGHT", "127.0.0.1", 1);
    store_remove_garden("A");
    CHECK_INT(g_ngardens, 1);
    CHECK_STR(g_gardens[0].name, "B");
    CHECK_INT(g_ndevices, 1);
    CHECK_STR(g_devices[0].id, "X2");
    store_remove_garden("khong-co");
    CHECK_INT(g_ngardens, 1);
}

static void test_save_and_load_roundtrip(void){
    reset();
    store_load("store.txt");
    store_add_garden("A", "Ha Noi, Cau Giay");
    store_add_device("A", "PUMP-1", "PUMP", "127.0.0.1", 7002);
    CDevice *d = store_add_device("A", "SEN-1", "SENSOR", "10.0.0.5", 7001);
    strcpy(d->token, "deadbeef");
    CHECK_INT(store_save(), 0);

    reset();
    CHECK_INT(store_load("store.txt"), 0);
    CHECK_INT(g_ngardens, 1);
    CHECK_STR(g_gardens[0].location, "Ha Noi, Cau Giay");
    CHECK_INT(g_ndevices, 2);
    CHECK_STR(store_find_device("PUMP-1")->token, "");
    CHECK_STR(store_find_device("SEN-1")->token, "deadbeef");
    CHECK_STR(store_find_device("SEN-1")->ip, "10.0.0.5");
    CHECK_INT(store_find_device("SEN-1")->port, 7001);
}

static void test_load_ignores_malformed_lines(void){
    write_file("bad.txt", "G|A|x\nrac\nD|A|thieu\nX|1|2|3\n\nD|A|P1|PUMP|1.2.3.4|5|-\n");
    reset();
    CHECK_INT(store_load("bad.txt"), 0);
    CHECK_INT(g_ngardens, 1);
    CHECK_INT(g_ndevices, 1);
}

static void test_save_fails_on_bad_path(void){
    store_load("khong_co_thu_muc/x.txt");
    CHECK_INT(store_save(), -1);
}

static void test_refresh_device_address(void){
    reset();
    CDevice *d = store_add_device("A", "P1", "PUMP", "127.0.0.1", 7001);
    CHECK(d != NULL);
    CHECK(store_add_device(d->garden, d->id, d->type, "127.0.0.2", 7002) == d);
    CHECK_STR(d->garden, "A");
    CHECK_STR(d->type, "PUMP");
    CHECK_STR(d->ip, "127.0.0.2");
    CHECK_INT(d->port, 7002);
}

static void test_save_replaces_file_atomically(void){
    write_file("atomic.txt", "G|Old|old\n");
    CHECK_INT(store_load("atomic.txt"), 0);
    FILE *reader = fopen("atomic.txt", "r");
    CHECK(reader != NULL);
    CHECK_INT(store_update_garden("Old", "New", "new"), 0);
    CHECK_INT(store_save(), 0);
    char line[64];
    CHECK(fgets(line, sizeof(line), reader) != NULL);
    CHECK_STR(line, "G|Old|old\n");
    fclose(reader);
    CHECK_INT(store_load("atomic.txt"), 0);
    CHECK(store_find_garden("New") != NULL);
}

static void test_save_rejects_stale_controller(void){
    write_file("shared.txt", "G|A|original\n");
    CHECK_INT(store_load("shared.txt"), 0);
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        store_update_garden("A", "A", "other controller");
        _exit(store_save() == 0 ? 0 : 1);
    }
    int status;
    waitpid(child, &status, 0);
    CHECK_INT(status, 0);
    CHECK_INT(store_update_garden("A", "A", "stale edit"), 0);
    CHECK_INT(store_save(), -1);
    CHECK_INT(errno, ESTALE);
    CHECK_INT(store_load("shared.txt"), 0);
    CHECK_STR(store_find_garden("A")->location, "other controller");
    int lock = open("shared.txt.lock", O_RDWR);
    CHECK_INT(flock(lock, LOCK_EX | LOCK_NB), 0);
    CHECK_INT(store_save(), -1);
    close(lock);
    CHECK_INT(store_save(), 0);
    CHECK_INT(store_save(), 0);
}

static void test_load_rejects_unusable_path(void){
    char path[400];
    memset(path, 'a', sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    CHECK_INT(store_load(path), -1);
    CHECK_INT(errno, ENAMETOOLONG);
    CHECK_INT(store_save(), -1);                 // chua doc duoc thi khong duoc ghi de
    CHECK_INT(errno, EIO);

    CHECK_INT(mkdir("la_thu_muc", 0700), 0);     // mo duoc nhung doc loi
    CHECK_INT(store_load("la_thu_muc"), -1);
    CHECK_INT(store_save(), -1);
}

static void test_load_odd_lines(void){
    // Dong thua truong, dong la co nhieu truong, va nhieu thiet bi hon suc chua
    FILE *f = fopen("odd.txt", "w");
    CHECK(f != NULL);
    fprintf(f, "G|A|x\nX|1|2|3|4|5|6\nD|A|P1|PUMP|1.2.3.4|5|tok|thua|nua|nua\n");
    for (int i = 0; i < MAX_CDEVICES; i++) fprintf(f, "D|A|Q%d|PUMP|1.2.3.4|5|tok\n", i);
    fclose(f);
    reset();
    CHECK_INT(store_load("odd.txt"), 0);
    CHECK_INT(g_ndevices, MAX_CDEVICES);
    CHECK_STR(store_find_device("P1")->token, "tok");

    CDevice *d = store_find_device("P1");        // chi doi cong, dia chi tro vao chinh no
    CHECK(store_add_device(d->garden, d->id, d->type, d->ip, 9) == d);
    CHECK_STR(d->ip, "1.2.3.4");
    CHECK_INT(d->port, 9);
}

static void reload(const char *path){
    write_file(path, "G|A|original\n");
    CHECK_INT(store_load(path), 0);
}

static void check_stale(void){
    CHECK_INT(store_save(), -1);
    CHECK_INT(errno, ESTALE);
}

static void test_save_detects_every_change(void){
    const char *path = "change.txt";
    struct stat st;
    struct timespec t[2];

    reload(path);                                // file bi xoa
    unlink(path);
    check_stale();

    CHECK_INT(store_load(path), -1);             // file vua duoc controller khac tao
    write_file(path, "G|B|moi\n");
    check_stale();

    reload(path);                                // ghi them, giu nguyen thoi gian sua
    stat(path, &st);
    t[0] = st.st_atim;
    t[1] = st.st_mtim;
    write_file(path, "G|A|original\nG|B|\n");
    utimensat(AT_FDCWD, path, t, 0);
    check_stale();

    reload(path);                                // cung kich thuoc, chi khac thoi gian sua
    stat(path, &st);
    t[0] = st.st_atim;
    t[1] = st.st_mtim;
    t[1].tv_sec += 5;
    utimensat(AT_FDCWD, path, t, 0);
    check_stale();
    reload(path);
    stat(path, &st);
    t[1] = st.st_mtim;
    t[1].tv_nsec = (t[1].tv_nsec + 1000) % 1000000000;
    utimensat(AT_FDCWD, path, t, 0);
    check_stale();

    reload(path);                                // khong kiem tra duoc file (lien ket vong)
    unlink(path);
    CHECK_INT(symlink(path, path), 0);
    CHECK_INT(store_save(), -1);
    CHECK_INT(errno, ELOOP);
}

/* ===================== Ghi file nguyen tu ===================== */

static int write_error(FILE *f, const void *unused){
    (void)unused;
    fputs("ghi do", f);
    errno = EIO;
    return -1;
}

/* /dev/full luon bao het dung luong khi ghi */
static int write_disk_full(FILE *f, const void *unused){
    (void)unused;
    int full = open("/dev/full", O_WRONLY);
    dup2(full, fileno(f));
    close(full);
    fputs("noi dung moi", f);
    return 0;
}

static int write_ok(FILE *f, const void *text){
    return fputs(text, f) < 0 ? -1 : 0;
}

static void test_failed_write_keeps_old_file(void){
    char buf[64];
    write_file("giu.txt", "cu");
    CHECK_INT(atomic_write_file("giu.txt", write_error, NULL), -1);
    CHECK_INT(errno, EIO);
    CHECK_INT(atomic_write_file("giu.txt", write_disk_full, NULL), -1);
    CHECK_INT(errno, ENOSPC);
    read_file("giu.txt", buf, sizeof(buf));
    CHECK_STR(buf, "cu");
    CHECK(system("ls giu.txt.tmp.* >/dev/null 2>&1") != 0);     // khong de lai file tam

    CHECK_INT(mkdir("dich", 0700), 0);                          // khong thay the duoc thu muc
    CHECK_INT(atomic_write_file("dich", write_ok, "moi"), -1);
    CHECK(system("ls dich.tmp.* >/dev/null 2>&1") != 0);
    CHECK_INT(atomic_write_file("giu.txt", write_ok, "moi"), 0);
    read_file("giu.txt", buf, sizeof(buf));
    CHECK_STR(buf, "moi");
}

int main(void){
    fprintf(stderr, "== test_store ==\n");
    RUN_TEST(test_load_missing_file);
    RUN_TEST(test_gardens);
    RUN_TEST(test_devices);
    RUN_TEST(test_remove_garden_with_devices);
    RUN_TEST(test_save_and_load_roundtrip);
    RUN_TEST(test_load_ignores_malformed_lines);
    RUN_TEST(test_save_fails_on_bad_path);
    RUN_TEST(test_refresh_device_address);
    RUN_TEST(test_save_replaces_file_atomically);
    RUN_TEST(test_save_rejects_stale_controller);
    RUN_TEST(test_load_rejects_unusable_path);
    RUN_TEST(test_load_odd_lines);
    RUN_TEST(test_save_detects_every_change);
    RUN_TEST(test_failed_write_keeps_old_file);
    return TEST_SUMMARY("test_store");
}
