/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef HLC_STARTUP_H_
#define HLC_STARTUP_H_

#include "common.h"

typedef enum {
    HLC_INIT_NONE = 0,
#define HLC_INIT_ITEM(label, initFn, finiFn, name) label
#include "hlc_startup_order.h.tmpl"
#undef HLC_INIT_ITEM
} HLC_INIT_LEVEL;
#define HLC_INIT_BASE HLC_INIT_SYSCALL
#define HLC_INIT_ALL HLC_INIT_DUMP

extern HLC_INIT_LEVEL g_hlcInitLevel;

/* 确保 HLC 已完成初始化；已初始化时直接返回，未完成时按当前进度继续初始化。 */
RETURN_CODE EnsureHlcInit(void);

#endif // HLC_STARTUP_H_