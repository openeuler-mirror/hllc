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