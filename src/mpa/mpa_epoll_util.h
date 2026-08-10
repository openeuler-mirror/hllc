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

STATIC RETURN_CODE AddEventIntoRdList(EpList *rdllist, EpItem epItem, uint32_t epEvent);
STATIC int TcpListenEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int TcpCommEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int UdpEpInProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int EpInEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int TcpCommEpOutProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int EpOutEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC void HlcEpollProcess(EventPoll *eventPoll);
STATIC void EpollEventProcess(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt,
    const sigset_t *sigmask);

#ifdef __cplusplus
}
#endif
#endif // MPA_EPOLL_UTIL_H_