/*
* Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
*/

#ifndef SOCK_YUSUR_H_
#define SOCK_YUSUR_H_

#include "common.h"

#define HLC_MK_DECL(ret, fn, args) extern ret (*yus_##fn) args
#include "declare_syscall.h.tmpl"

RETURN_CODE InitYuscall(void);
#endif // SOCK_YUSUR_H_