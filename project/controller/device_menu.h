#ifndef DEVICE_MENU_H
#define DEVICE_MENU_H

void print_result(int code, const char *msg);
const char *label_of(const char *type, const char *key);
void menu_connect(void);
void menu_change_password(void);
void menu_power(void);
void menu_set_params(void);
void menu_direct_control(void);
void menu_info(void);
void menu_log(void);

#endif
