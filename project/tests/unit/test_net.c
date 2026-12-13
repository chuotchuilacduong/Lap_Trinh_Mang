/* Unit test cho common/net.c: bo dem dong, gui/nhan, ket noi TCP */
#include "test.h"
#include "net.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <time.h>
#include <errno.h>

static int sv[2];
static void open_pair(void);
static void close_pair(void);

static void *trickle(void *arg){
    int fd = *(int *)arg;
    for (int i = 0; i < 10; i++) {
        usleep(30000);
        send(fd, "x", 1, MSG_NOSIGNAL);
    }
    return NULL;
}

static void test_total_receive_deadline(void){
    StreamBuf sb;
    char out[64];
    struct timespec start, end;
    pthread_t thread;
    open_pair();
    sb_init(&sb);
    pthread_create(&thread, NULL, trickle, &sv[1]);
    clock_gettime(CLOCK_MONOTONIC, &start);
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 100), -1);
    CHECK_INT(errno, ETIMEDOUT);
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = end.tv_sec - start.tv_sec + (end.tv_nsec - start.tv_nsec) / 1e9;
    CHECK(elapsed < 0.28);
    pthread_join(thread, NULL);
    close_pair();
}

static void open_pair(void){
    socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
}

static void close_pair(void){
    close(sv[0]);
    close(sv[1]);
}

static int bound_port(int fd){
    struct sockaddr_in a;
    socklen_t len = sizeof(a);
    getsockname(fd, (struct sockaddr *)&a, &len);
    return ntohs(a.sin_port);
}

static void test_partial_and_multiple_lines(void){
    StreamBuf sb;
    char out[64];
    open_pair();
    sb_init(&sb);

    // Nua thong diep: chua co dong hoan chinh
    CHECK_INT(write(sv[1], "HEL", 3), 3);
    CHECK_INT(sb_fill(&sb, sv[0]), 3);
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 0);

    // Phan con lai + 2 thong diep dinh lien trong 1 lan nhan
    CHECK_INT(write(sv[1], "LO\r\nA\nB\r\n", 9), 9);
    CHECK_INT(sb_fill(&sb, sv[0]), 9);
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "HELLO");
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "A");
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "B");
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 0);
    CHECK_INT(sb.len, 0);
    close_pair();
}

static void test_empty_line(void){
    StreamBuf sb;
    char out[8];
    sb_init(&sb);
    memcpy(sb.buf, "\r\n", 2);
    sb.len = 2;
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "");
}

static void test_line_longer_than_output(void){
    StreamBuf sb;
    char out[5];
    sb_init(&sb);
    memcpy(sb.buf, "0123456789\nOK\n", 14);
    sb.len = 14;
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), -1);
    // Dong qua dai bi bo, dong tiep theo van doc duoc
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "OK");
}

static void test_buffer_overflow_without_newline(void){
    StreamBuf sb;
    char out[64];
    open_pair();
    sb_init(&sb);
    memset(sb.buf, 'x', SB_CAP);
    sb.len = SB_CAP;
    CHECK_INT(sb_fill(&sb, sv[0]), -1);           // bo dem day, khong doc them
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), -1);
    CHECK_INT(sb.len, 0);                          // da bo toan bo
    // Duoi dong loi khong duoc xem nhu mot lenh moi.
    CHECK_INT(write(sv[1], "QUIT\r\nOK\n", 9), 9);
    CHECK_INT(sb_fill(&sb, sv[0]), 9);
    CHECK_INT(sb_getline(&sb, out, sizeof(out)), 1);
    CHECK_STR(out, "OK");
    CHECK_INT(sb.discarding, 0);
    close_pair();
}

static void test_fill_eof(void){
    StreamBuf sb;
    open_pair();
    sb_init(&sb);
    close(sv[1]);
    CHECK_INT(sb_fill(&sb, sv[0]), 0);
    close(sv[0]);
}

static void test_send_and_recv_line(void){
    StreamBuf sb;
    char out[64];
    open_pair();
    sb_init(&sb);
    CHECK_INT(send_linef(sv[1], "%d %s", 200, "OK"), 0);
    CHECK_INT(send_linef(sv[1], "LINE2"), 0);
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 1000), 1);
    CHECK_STR(out, "200 OK");
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 1000), 1);
    CHECK_STR(out, "LINE2");
    close_pair();
}

static void test_send_linef_truncates(void){
    static char big[6000], got[8000];
    memset(big, 'x', sizeof(big) - 1);
    open_pair();
    CHECK_INT(send_linef(sv[1], "%s", big), 0);
    close(sv[1]);
    size_t total = 0;
    ssize_t n;
    while ((n = read(sv[0], got + total, sizeof(got) - total)) > 0) total += n;
    CHECK_INT(total, SB_CAP - 1);                  // SB_CAP-3 ky tu + "\r\n"
    CHECK(got[total - 2] == '\r' && got[total - 1] == '\n');
    close(sv[0]);
}

static void test_recv_line_timeout_and_close(void){
    StreamBuf sb;
    char out[64];
    open_pair();
    sb_init(&sb);
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 50), -1);
    CHECK_INT(write(sv[1], "partial", 7), 7);
    close(sv[1]);
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 1000), 0);
    close(sv[0]);
}

static void test_recv_line_too_long_and_error(void){
    StreamBuf sb;
    char out[10];
    open_pair();
    sb_init(&sb);
    send_linef(sv[1], "%s", "day-la-mot-dong-rat-dai");
    CHECK_INT(recv_line(sv[0], &sb, out, sizeof(out), 1000), -1);
    close_pair();

    // recv() tren fd khong phai socket -> loi
    int fd = open("/dev/null", O_RDONLY);
    sb_init(&sb);
    CHECK_INT(recv_line(fd, &sb, out, sizeof(out), 100), -1);
    close(fd);
}

static void test_send_all_broken_pipe(void){
    open_pair();
    close(sv[0]);
    CHECK_INT(send_all(sv[1], "x", 1), -1);
    CHECK_INT(send_linef(sv[1], "x"), -1);
    close(sv[1]);
}

static void test_tcp_listen_and_connect(void){
    int lfd = tcp_listen(0);
    CHECK(lfd >= 0);
    int port = bound_port(lfd);

    int c = tcp_connect("127.0.0.1", port, 1000);
    CHECK(c >= 0);
    int s = accept(lfd, NULL, NULL);
    CHECK(s >= 0);
    send_linef(c, "PING");
    StreamBuf sb;
    char out[16];
    sb_init(&sb);
    CHECK_INT(recv_line(s, &sb, out, sizeof(out), 1000), 1);
    CHECK_STR(out, "PING");

    // Cong da co socket dang nghe -> bind that bai
    CHECK_INT(tcp_listen(port), -1);
    close(c);
    close(s);
    close(lfd);
}

static void test_tcp_connect_failures(void){
    CHECK_INT(tcp_connect("khong-phai-ip", 80, 100), -1);

    int lfd = tcp_listen(0);
    int port = bound_port(lfd);
    close(lfd);
    CHECK_INT(tcp_connect("127.0.0.1", port, 1000), -1);   // bi tu choi
    CHECK_INT(tcp_connect("10.255.255.1", 9, 100), -1);    // khong toi duoc / het thoi gian
}

int main(void){
    fprintf(stderr, "== test_net ==\n");
    RUN_TEST(test_partial_and_multiple_lines);
    RUN_TEST(test_total_receive_deadline);
    RUN_TEST(test_empty_line);
    RUN_TEST(test_line_longer_than_output);
    RUN_TEST(test_buffer_overflow_without_newline);
    RUN_TEST(test_fill_eof);
    RUN_TEST(test_send_and_recv_line);
    RUN_TEST(test_send_linef_truncates);
    RUN_TEST(test_recv_line_timeout_and_close);
    RUN_TEST(test_recv_line_too_long_and_error);
    RUN_TEST(test_send_all_broken_pipe);
    RUN_TEST(test_tcp_listen_and_connect);
    RUN_TEST(test_tcp_connect_failures);
    return TEST_SUMMARY("test_net");
}
