/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: map select 内部方法
* Created: 2025/10/29
*/

#ifndef MPA_SELECT_UTIL_H_
#define MPA_SELECT_UTIL_H_
#include "common.h"
#include "mpa_select.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC RETURN_CODE IsFdReadable(int fd);
STATIC RETURN_CODE IsFdWriteable(int fd);
STATIC RETURN_CODE IsFdExcept(int fd);
STATIC void SelectEventProcess(HLC_FD_SET *sysSelectArgs, SYS_SELECT_PARAMS *hlcselectArgs,
                               HLC_FD_SET *hlcFdset, int *readyFd);
STATIC void ClearArgs(SYS_SELECT_PARAMS *selectArgs);
STATIC int HlcSelectBlockMode(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset,
    HLC_FD_SET *sysSelectArgs, HLC_FD_SET *tmpSysSelectArgs);
STATIC int HlcSelectTimeoutMode(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset,
    HLC_FD_SET *sysSelectArgs, HLC_FD_SET *tmpSysSelectArgs);
#ifdef __cplusplus
}
#endif
#endif // MPA_SELECT_UTIL_H_