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
#ifndef __MPA_SELECT_H__
#define __MPA_SELECT_H__

#include <sys/select.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    fd_set rdset;
    fd_set wrset;
    fd_set exset;
} HLC_FD_SET;

typedef struct {
    int             maxfd;
    fd_set          *rdset;
    fd_set          *wrset;
    fd_set          *exset;
    struct timeval  *timeout;
} SYS_SELECT_PARAMS;

int HlcSelect(SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *fdset);
RETURN_CODE ValidateSelectArgs(int maxfd, struct timeval *timeout);
void InitSelectArgs(int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout,
                    SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset);

#ifdef __cplusplus
}
#endif
#endif