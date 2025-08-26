/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp mgr实现类
* Created: 2025/08/16
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include "common.h"
#include "log.h"
#include "udp_mgr.h"

RETURN_CODE UdpSocketCreate(Socket **out, int fd, int domain, int sflag)
{
    if (out == NULL) {
        HLC_LOG_ERROR("Output socket ptr is NULL.");
        return HLC_ERR;
    }

    UdpSocket *sock = (UdpSocket*)calloc(1, sizeof(UdpSocket));
    if (sock == NULL) {
        HLC_LOG_ERROR("Allocate udp socket failed, errno=%d.", errno);
        return HLC_ERR;
    }

    sock->sock.status = SOCKET_STATUS_CREATED;
    sock->sock.sflag = (uint32_t)sflag;
    sock->sock.type = SOCKET_TYPE_UDP;
    sock->sock.fd = fd;
    sock->sock.domain = domain;
    *out = &(sock->sock);
    return HLC_OK;
}