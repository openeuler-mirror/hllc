/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: udp 组播
* Created: 2025/08/16
*/
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <semaphore.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include "securec.h"
#include "hlc_config.h"
#include "common.h"
#include "shm_def.h"
#include "shm_mgr.h"
#include "ubr_trx.h"
#include "ip_utils.h"
#include "ubs_mem_def.h"
#include "ubs_mem.h"
#include "ubr_listener.h"
#include "timer_mgr.h"
#include "port_mgr.h"
#include "udp_mgr.h"
#include "udp_mcast.h"

size_t GetMulticastStatusTableShmSize(void)
{
    size_t requiredMemory = (g_hlcConfig->hlcMaxPort - g_hlcConfig->hlcMinPort + 1) * MAX_NODE_NUM *
        (size_t)g_hlcConfig->udpMulticastIpRangeSize * (sizeof(MulticastStatus));
    size_t requiredBlock = (requiredMemory + SHM_ALLOC_UNIT_SIZE - 1) / SHM_ALLOC_UNIT_SIZE;
    return requiredBlock * SHM_ALLOC_UNIT_SIZE;
}

UDP_TRX_TYPE ShmType(const char *name)
{
    /*
    Unicast:
    HLC_IP:PORT_IP:PORT_S/C                          total 3'_', 2'_' before second':'
    HLC_IP:PORT_IP:PORT_IDX_IDX_S/C                  total 5'_', 2'_' before second':'
    Multicast：
    HLC_IP:PORT_NODE_IP:PORT_NODE_S/C                total 5'_', 3'_' before second':'
    HLC_IP:PORT_NODE_IP:PORT_NODE_IDX_IDX_S/C        total 7'_', 3'_' before second':'
    */
    int count = 0;
    int colonCount = 0;
    while (*name != '\0' && colonCount <= 1) {
        if (*name == ':') {
            colonCount++;
        }
        if (*name == '_') {
            count++;
        }
        name++;
    }

    if (count > 2) { // 大于2则为组播共享内存
        return UDP_TRX_TYPE_MULTICAST;
    }

    return UDP_TRX_TYPE_NORMAL;
}

uint64_t GetMulticastAddrOffset(const UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex)
{
    // 上层确保sock, addr非空
    uint16_t realPort = ntohs(addr->sin_port);
    uint32_t portIndex = realPort - g_hlcConfig->hlcMinPort;
    uint32_t ipRangeIndex = (uint32_t)IPV4Offset(g_hlcConfig->minMulticastIp.addr.s_addr, addr->sin_addr.s_addr);
    return (ipRangeIndex * sock->trxTable.portRangeSize * MAX_NODE_NUM) + portIndex * MAX_NODE_NUM + nodeIndex;
}

RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener)
{
    RETURN_CODE ret = HLC_OK;

    if (multicastListener == NULL || multicastListener->listener == NULL) {
        return ret;
    }

    DeleteTimerSafe(multicastListener->notifierFd);
    DeleteTimerSafe(multicastListener->timerFd);
    /* 尝试删除socket中的listener */
    ret = UbrListenerDestroy(multicastListener->listener);
    while (ret == SHM_ERR_RESOURCE_ATTACHED) {
        HLC_LOG_WARN_LIMIT("Attempt to destroy listener. Some resources are still attached.");
        ret = UbrListenerDestroy(multicastListener->listener);
        usleep(LISTENER_DESTROY_RETRY_INTERVAL);
    }

    if (ret != HLC_OK) {
        HLC_LOG_ERROR("Failed to destroy listener. ret=%d.", ret);
    }
    multicastListener->listener = NULL;
    return ret;
}

RETURN_CODE CloseUdpMultiListener(UdpSocket * const udpSocket)
{
    if (udpSocket->multicastListener == NULL) {
        return HLC_OK;
    }
    
    RETURN_CODE ret = HLC_OK;
    for (uint32_t index = 0;index < g_hlcConfig->udpMulticastIpRangeSize; index++) {
        (void)UdpMultiListenerDestroy(&udpSocket->multicastListener[index]);
    }
    udpSocket->multicastListener = NULL;
    return ret;
}