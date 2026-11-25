/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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