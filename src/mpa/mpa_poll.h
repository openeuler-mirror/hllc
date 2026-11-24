/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
 */

#ifndef MPA_POLL_H_
#define MPA_POLL_H_

#include <sys/poll.h>
#include <time.h>
#include "common.h"
#include "socket_def.h"

#ifdef __cplusplus
extern "C" {
#endif


// poll统一实现, 采用ppoll语义(ptimeout为NULL表示无限阻塞, sigmask为NULL表示不屏蔽信号);
// poll入口由拦截层将毫秒超时归一化为timespec后调用
int Poll(struct pollfd *fds, nfds_t nfds, const struct timespec *ptimeout, const sigset_t *sigmask);


#ifdef __cplusplus
}
#endif

#endif // MPA_POLL_H_