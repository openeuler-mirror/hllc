/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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

#ifndef MPA_POLL_UTIL_H_
#define MPA_POLL_UTIL_H_

#include <sys/poll.h>
#include "common.h"
#include "socket_def.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC int TcpCommPollInProcess(Socket *socket);
STATIC int UdpPollInProcess(Socket *socket);
STATIC int TcpListenPollInProcess(Socket *socket);
STATIC int PollInEventProcess(Socket *socket);
STATIC int TcpCommPollOutProcess(Socket *socket);
STATIC int UdpPollOutProcess(const Socket *socket);
STATIC int PollOutEventProcess(Socket *socket);
STATIC Socket *PollAcquireSocket(int fd);
STATIC int PollProcessNoSocket(struct pollfd *pfd, const sigset_t *sigmask);
STATIC int PollProcessInEvent(Socket *socket, struct pollfd *pfd, int *rdCnt);
STATIC int PollProcessOutEvent(Socket *socket, struct pollfd *pfd, int *rdCnt);
STATIC void PollEventProcess(struct pollfd *fds, nfds_t nfds, int *rdCnt, const sigset_t *sigmask);
STATIC int PollBlocking(struct pollfd *fds, nfds_t nfds, const sigset_t *sigmask);
STATIC int PollNonBlocking(struct pollfd *fds, nfds_t nfds, uint64_t timeout, const sigset_t *sigmask);

#ifdef __cplusplus
}
#endif

#endif // MPA_POLL_UTIL_H_