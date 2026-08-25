/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
 */
 
#ifndef HLC_RUNTIME_H
#define HLC_RUNTIME_H
 
#include <stdbool.h>
#include "common.h"
 
#ifdef __cplusplus
extern "C" {
#endif
RETURN_CODE HlcRuntimeEnter(void);
void HlcRuntimeLeave(void);
bool HlcRuntimeIsExiting(void);
#ifdef __cplusplus
}
#endif
 
#endif