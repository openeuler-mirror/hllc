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

#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "common.h"
#include "thread_lock.h"
#include "ubr_mgr.h"
#include "socket_mgr.h"
#include "tcp_mgr.h"
#include "ubr_trx.h"
#include "ub_event_cb.h"

uint64_t g_ubEventCnt = 0;

typedef struct {
    ubsmem_fault_type_t code;
    const char *desc;
} FaultInfoMap;

static const FaultInfoMap FAULT_DESC_MAP[] = {
    {UBMEM_ATOMIC_DATA_ERR, "UBMEM_ATOMIC_DATA_ERR"},
    {UBMEM_READ_DATA_ERR, "UBMEM_READ_DATA_ERR"},
    {UBMEM_FLOW_POISON, "UBMEM_FLOW_POISON"},
    {UBMEM_FLOW_READ_AUTH_POISON, "UBMEM_FLOW_READ_AUTH_POISON"},
    {UBMEM_FLOW_READ_AUTH_RESPERR, "UBMEM_FLOW_READ_AUTH_RESPERR"},
    {UBMEM_TIMEOUT_POISON, "UBMEM_TIMEOUT_POISON"},
    {UBMEM_TIMEOUT_RESPERR, "UBMEM_TIMEOUT_RESPERR"},
    {UBMEM_READ_DATA_POISON, "UBMEM_READ_DATA_POISON"},
    {UBMEM_READ_DATA_RESPERR, "UBMEM_READ_DATA_RESPERR"},
    {UBMEM_MAR_NOPORT_VLD_INT_ERR, "UBMEM_MAR_NOPORT_VLD_INT_ERR"},
    {UBMEM_MAR_FLUX_INT_ERR, "UBMEM_MAR_FLUX_INT_ERR"},
    {UBMEM_MAR_WITHOUT_CXT_ERR, "UBMEM_MAR_WITHOUT_CXT_ERR"},
    {UBMEM_RSP_BKPRE_OVER_TIMEOUT_ERR, "UBMEM_RSP_BKPRE_OVER_TIMEOUT_ERR"},
    {UBMEM_MAR_NEAR_AUTH_FAIL_ERR, "UBMEM_MAR_NEAR_AUTH_FAIL_ERR"},
    {UBMEM_MAR_FAR_AUTH_FAIL_ERR, "UBMEM_MAR_FAR_AUTH_FAIL_ERR"},
    {UBMEM_MAR_TIMEOUT_ERR, "UBMEM_MAR_TIMEOUT_ERR"},
    {UBMEM_MAR_ILLEGAL_ACCESS_ERR, "UBMEM_MAR_ILLEGAL_ACCESS_ERR"},
    {UBMEM_REMOTE_READ_DATA_ERR_OR_WRITE_RESPONSE_ERR, "UBMEM_REMOTE_READ_DATA_ERR_OR_WRITE_RESPONSE_ERR"},
    {UBMEM_EXPORT_NODE_FAULT, "UBMEM_EXPORT_NODE_FAULT"},
    {UBMEM_HEALTHY, "UBMEM_HEALTHY"},
};

static const char* GetFaultDescString(ubsmem_fault_type_t faultCode)
{
    for (size_t i = 0; i < sizeof(FAULT_DESC_MAP) / sizeof(FAULT_DESC_MAP[0]); i++) {
        if (FAULT_DESC_MAP[i].code == faultCode) {
            return FAULT_DESC_MAP[i].desc;
        }
    }
    HLC_LOG_ERROR("Invalid ubs_mem fault code=%d", faultCode);
    return "UNKNOWN_FAULT_CODE";
}

static RETURN_CODE UbEventClearListenerResource(UbrListener *listener, ubsmem_fault_type_t faultType)
{
    int fd = (int)listener->listenerShm.fd;
    const char *desc = GetFaultDescString(faultType);
    HLC_LOG_INFO("Ub event callback, the fd of the faulty link is %d, faultType=%s", fd, desc);
    if (fd < 0 || (uint32_t)fd >= g_socketMgr.capacity || g_socketMgr.table[fd] == NULL) {
        HLC_LOG_ERROR("Invalid listener fd=%d, out of socket table capacity=%u or slot is NULL.",
            fd, g_socketMgr.capacity);
        return HLC_ERR;
    }
    if (g_socketMgr.table[fd]->type != SOCKET_TYPE_TCP_LISTEN) {
        HLC_LOG_ERROR("Invalid socket type for listener fd=%d, type=%u.", fd, g_socketMgr.table[fd]->type);
        return HLC_ERR;
    }
    TcpSocket *tcpSock = GET_TCP_SOCKET(g_socketMgr.table[fd]);
    TcpListenSocket *tcpListenSock = GET_TCP_LISTEN_SOCKET(&tcpSock->sock);
    return TcpListenSocketClose(tcpListenSock);
}

int32_t UbEventCallback(const char *shmName, ubsmem_fault_type_t faultType)
{
    if (UNLIKELY(shmName == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, shm name is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_ubrMgr.trxMgr == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, trx mgr is null.");
        return HLC_ERR;
    }
    if (UNLIKELY(g_ubrMgr.listenerMgr == NULL)) {
        HLC_LOG_ERROR("Ub event callback failed, listener mgr is null.");
        return HLC_ERR;
    }
    HLC_LOG_INFO("Ub event callback is processing. shm name is \"%s\".", shmName);

    for (uint32_t i = 0; i < g_ubrMgr.trxCap; ++i) {
        if (g_ubrMgr.trxMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
            continue;
        }

        if (strcmp(g_ubrMgr.trxMgr[i].localShm.name, shmName) == 0 ||   // 故障链路为该trx的本端shm
            strcmp(g_ubrMgr.trxMgr[i].remoteShm.name, shmName) == 0) {  // 故障链路为该trx的对端shm
            ++g_ubEventCnt;
            int fd = (int)g_ubrMgr.trxMgr[i].localShm.fd;
            const char *desc = GetFaultDescString(faultType);
            HLC_LOG_INFO("Ub event callback, the fd of the faulty link is %d, faultType=%s", fd, desc);
            return UbrPassiveClearTrx(&g_ubrMgr.trxMgr[i], fd, UBR_UB_EVENT);
        }
    }
    for (uint32_t i = 0; i < g_ubrMgr.listenerCap; ++i) {
        if (g_ubrMgr.listenerMgrUnitStatus[i] == UBR_MGR_UNIT_FREE) {
            continue;
        }

        if (strcmp(g_ubrMgr.listenerMgr[i].listenerShm.name, shmName) == 0) {
            ++g_ubEventCnt;
            return UbEventClearListenerResource(&g_ubrMgr.listenerMgr[i], faultType);
        }
    }
    return HLC_ERR;
}
