#include "garden_store.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void assert_rejected(const char *name, const char *location){
    Garden gardens[MAX_GARDENS];
    CDevice devices[MAX_CDEVICES];
    memcpy(gardens, g_gardens, sizeof(gardens));
    memcpy(devices, g_devices, sizeof(devices));
    assert(store_update_garden("RauMoi", name, location) == -1);
    assert(memcmp(gardens, g_gardens, sizeof(gardens)) == 0);
    assert(memcmp(devices, g_devices, sizeof(devices)) == 0);
    assert(g_ngardens == 2 && g_ndevices == 3);
}

int main(void){
    char path[] = "/tmp/garden-store-test-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    assert(store_load(path) == 0);
    assert(store_add_garden("Rau", "San thuong"));
    assert(store_add_garden("Hoa", "San truoc"));
    CDevice *pump = store_add_device("Rau", "PUMP-1", "PUMP", "127.0.0.1", 7002);
    assert(pump);
    snprintf(pump->token, sizeof(pump->token), "token-da-xac-thuc");
    assert(store_add_device("Rau", "SEN-1", "SENSOR", "127.0.0.1", 7001));
    assert(store_add_device("Hoa", "LIGHT-1", "LIGHT", "127.0.0.1", 7004));
    CDevice original = *pump;

    assert(store_update_garden("Rau", "RauMoi", "Ban cong") == 0);
    assert(store_find_garden("Rau") == NULL);
    assert(store_count_devices("RauMoi") == 2);
    assert(store_count_devices("Hoa") == 1);
    snprintf(original.garden, sizeof(original.garden), "RauMoi");
    assert(memcmp(pump, &original, sizeof(original)) == 0);

    assert_rejected("Hoa", "Vi tri khac");
    assert_rejected("", "Vi tri khac");
    assert_rejected("Co dau cach", "Vi tri khac");
    assert_rejected("Co\ttab", "Vi tri khac");
    assert_rejected("Co|dau", "Vi tri khac");
    assert_rejected("Co\ndong", "Vi tri khac");
    assert_rejected("12345678901234567890123456789012", "Vi tri khac");
    assert_rejected("RauMoi", "Mo ta|hong");
    assert_rejected("RauMoi", "Mo ta\rhong");
    char long_location[65];
    memset(long_location, 'x', sizeof(long_location) - 1);
    long_location[sizeof(long_location) - 1] = '\0';
    assert_rejected("RauMoi", long_location);
    assert(store_update_garden("KhongTonTai", "Moi", "") == -1);

    /* Doi vi tri voi ten cu va cac tham so tro vao chinh du lieu cua vuon. */
    Garden *g = store_find_garden("RauMoi");
    assert(g);
    assert(store_update_garden(g->name, g->name, "Vi tri moi") == 0);
    assert(store_update_garden(g->name, "RauMoi", g->location) == 0);
    assert(store_save() == 0);
    assert(store_load(path) == 0);
    g = store_find_garden("RauMoi");
    assert(g && strcmp(g->location, "Vi tri moi") == 0);
    pump = store_find_device("PUMP-1");
    assert(pump && memcmp(pump, &original, sizeof(original)) == 0);
    assert(store_count_devices("RauMoi") == 2);
    assert(store_count_devices("Hoa") == 1);

    /* Sua duoc vuon chua co thiet bi va mo ta rong. */
    assert(store_add_garden("Trong", ""));
    assert(store_update_garden("Trong", "VuonTrong", "") == 0);
    assert(store_count_devices("VuonTrong") == 0);
    unlink(path);
    puts("PASS: sua vuon, tu choi du lieu sai, giu thiet bi/token, luu va nap lai");
    return 0;
}
