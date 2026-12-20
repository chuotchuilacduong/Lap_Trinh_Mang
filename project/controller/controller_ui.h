#ifndef CONTROLLER_UI_H
#define CONTROLLER_UI_H

#include <stddef.h>
#include "garden_store.h"

#define MAX_KV 32

typedef struct {
    char key[32];
    char val[128];
} KV;

int save_store_checked(void);
int read_line(const char *prompt, char *buf, size_t sz);
int read_int(const char *prompt, int def);
void read_password(const char *prompt, char *buf, size_t sz);
int valid_word(const char *s);
void pause_enter(void);
int device_call(CDevice *d, char *msg, size_t sz, const char *fmt, ...);
int parse_kv(char *s, KV *kv, int max);
const char *kv_get(const KV *kv, int n, const char *key);
void print_device_table(const char *garden);
CDevice *choose_device(void);
int do_connect(CDevice *d);

Garden *choose_garden(int allow_create);
void menu_gardens(void);

#endif
