/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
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