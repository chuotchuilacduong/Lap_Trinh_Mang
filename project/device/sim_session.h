#ifndef SIM_SESSION_H
#define SIM_SESSION_H

#include "device.h"

/* 0: khoi phuc, 1: chua co hoac danh sach thiet bi/vuon thay doi, -1: loi. */
int sim_session_load(Device *devices, int count);
int sim_session_save(const Device *devices, int count);

#endif
