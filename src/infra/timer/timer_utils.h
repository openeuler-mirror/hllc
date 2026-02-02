/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: TIMER util functions
* Created: 2026/01/31
*/

#ifndef TIMER_UTILS_H_
#define TIMER_UTILS_H_
#include "common.h"
#ifdef __cplusplus
extern "C" {
#endif
STATIC RETURN_CODE StartTimeEpoll(void);
STATIC RETURN_CODE ExecuteCallback(int32_t timerFd);
#ifdef __cplusplus
}
#endif
#endif // TIMER_UTILS_H_