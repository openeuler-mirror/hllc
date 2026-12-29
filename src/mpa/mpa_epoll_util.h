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
STATIC int TcpCommEpHupProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC int EpHupEventProcess(EventPoll *eventPoll, EpItem epItem, Socket *socket);
STATIC void HlcEpollProcess(EventPoll *eventPoll);
STATIC void EpollEventProcess(EventPoll *eventPoll, struct epoll_event *events, int maxevents, int *rdCnt,
    const sigset_t *sigmask);

#ifdef __cplusplus
}
#endif
#endif // MPA_EPOLL_UTIL_H_