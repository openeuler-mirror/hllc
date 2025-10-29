/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: map epoll 内部方法
* Created: 2025/10/29
*/

#ifndef MPA_EPOLL_UTIL_H_
#define MPA_EPOLL_UTIL_H_
#include "common.h"
#include "mpa_epoll.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC int EpInEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int EpOutEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC void EpollEventProcess(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt);

#ifdef __cplusplus
}
#endif
#endif // MPA_EPOLL_UTIL_H_