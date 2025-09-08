/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */
#ifndef __MPA_SELECT_H__
#define __MPA_SELECT_H__

#include <sys/select.h>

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
RETURN_CODE ValidateSelectArgs(int maxfd, struct timeval *timeout,
                               fd_set *rdset, fd_set *wrset, fd_set *exset);
void InitSelectArgs(int maxfd, fd_set *rdset, fd_set *wrset, fd_set *exset, struct timeval *timeout,
                    SYS_SELECT_PARAMS *hlcselectArgs, HLC_FD_SET *hlcFdset);

#endif