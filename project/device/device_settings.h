#ifndef DEVICE_SETTINGS_H
#define DEVICE_SETTINGS_H

#include "device.h"

#define AUTO_COOLDOWN 15

void dev_fmt_hm(int minutes, char *buf);
void dev_set_default_params(Device *d);
int dev_parse_num(const char *s, double *out, double lo, double hi);
int dev_valid_app_id(const char *id);
int dev_apply_param(Device *d, const char *key, const char *val);
int dev_check_params(const Device *d);
void dev_format_params(const Device *d, char *buf, size_t sz);

#endif
