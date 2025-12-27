/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef HLC_STARTUP_H_
#define HLC_STARTUP_H_

typedef enum {
    HLC_INIT_NONE = 0,
#define HLC_INIT_ITEM(label, initFn, finiFn, name) label
#include "hlc_startup_order.h.tmpl"
#undef HLC_INIT_ITEM
} HLC_INIT_LEVEL;
#define HLC_INIT_BASE HLC_INIT_SYSCALL
#define HLC_INIT_ALL HLC_INIT_SOCKET_MGR

extern HLC_INIT_LEVEL g_hlcInitLevel;

#endif // HLC_STARTUP_H_