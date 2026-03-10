/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UB_EVENT_CB_H_
#define UB_EVENT_CB_H_

#include <stdint.h>
#include "ubs_mem_def.h"

#ifdef __cplusplus
extern "C" {
#endif

extern uint64_t g_ubEventCnt;

int32_t UbEventCallback(const char *shmName, ubsmem_fault_type_t faultType);

#ifdef __cplusplus
}
#endif
#endif // UB_EVENT_CB_H_