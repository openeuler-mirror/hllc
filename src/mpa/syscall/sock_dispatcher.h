/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/
#ifndef SOCK_DISPATCHER_H_
#define SOCK_DISPATCHER_H_

#include "common.h"

#define HLC_MK_DECL(ret, fn, args) extern ret (*hlc_nic_##fn) args
#include "declare_syscall.h.tmpl"

RETURN_CODE InitSockDispatcher(void);
#endif
