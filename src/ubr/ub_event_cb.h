/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UB_EVENT_CB_H_
#define UB_EVENT_CB_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern uint64_t g_ubEventCnt;

int32_t UbEventCallback(const char *shmName);

#ifdef __cplusplus
}
#endif
#endif // UB_EVENT_CB_H_