/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef PORT_MGR_H_
#define PORT_MGR_H_

#include <stdint.h>
#include <sys/socket.h>
#include "socket_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C"
{
#endif

RETURN_CODE MemcpyForAddr(int fd, Socket *sock, struct sockaddr_in *addrIn);
RETURN_CODE BindAddrToSocket(Socket *sock, struct sockaddr addr);

#ifdef __cplusplus
}
#endif
#endif // PORT_MGR_H_