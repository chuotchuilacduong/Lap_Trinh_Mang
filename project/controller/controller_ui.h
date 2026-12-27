#ifndef CONTROLLER_UI_H
#define CONTROLLER_UI_H

#include <stddef.h>
#include "device_client.h"
#include "garden_store.h"

int save_store_checked(void);
int read_line(const char *prompt, char *buf, size_t sz);
int read_int(const char *prompt, int def);
void read_password(const char *prompt, char *buf, size_t sz);
int valid_word(const char *s);
void pause_enter(void);
int device_call(CDevice *d, char *msg, size_t sz, const char *fmt, ...);
void print_device_table(const char *garden);
CDevice *choose_device(void);
int do_connect(CDevice *d);

Garden *choose_garden(int allow_create);
void menu_gardens(void);

#endif
