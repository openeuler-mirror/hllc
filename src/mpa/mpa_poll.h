/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
 */

#ifndef MPA_POLL_H_
#define MPA_POLL_H_

#include <sys/poll.h>
#include "common.h"
#include "socket_def.h"

#ifdef __cplusplus
extern "C" {
#endif


int Poll(struct pollfd *fds, nfds_t nfds, int64_t timeout, uint32_t timeConvert, const sigset_t *sigmask);


#ifdef __cplusplus
}
#endif

#endif // MPA_POLL_H_