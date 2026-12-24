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

#ifndef UDP_MCAST_H_
#define UDP_MCAST_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "shm_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MULTICAST_STATUS_TABLE_MAX_SIZE_BYTE MAX_MULTICAST_STATUS_TABLE_SIZE
#define UDP_SOCKET_LOCK_NAME "hlc_udp_socket"
#define MULTICAST_STATUS_TABLE_NAME "MULTICAST_STATUS_TABLE"
#define MULTICAST_NOTIFY_FREQ 1000000 // 1 ms
#define MULTICAST_MAP_FREQ 100000000 // 100 ms

size_t GetMulticastStatusTableShmSize(void);
UDP_TRX_TYPE ShmType(const char *name);
uint64_t GetMulticastAddrOffset(const UdpSocket *sock, const struct sockaddr_in *addr, uint32_t nodeIndex);

RETURN_CODE UdpMultiListenerDestroy(MultiListener *multicastListener);
RETURN_CODE CloseUdpMultiListener(UdpSocket * const udpSocket);

RETURN_CODE InitUdpSocketConnectStatusTable(MultitConnect **table);
void DestroyUdpSocketMultitConnect(MultitConnect **table);
MultitConnect *GetMultitConnect(MultitConnect **table, uint64_t offset, bool create);
ssize_t MulticastSendto(UdpSocket *const sock, const uint8_t *buf, const size_t size, int flags,
    const struct sockaddr *destAddr, socklen_t addrLen);
ssize_t MulticastSendmsg(UdpSocket *sock, const struct sockaddr *destAddr,
    const struct iovec *iov, int iovcnt);
RETURN_CODE AddTrxMulticast(UdpTrxComponent *component, UbrTrx *trx, UDP_MULTICAST_PARAM multicastFlag);
RETURN_CODE JoinMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
RETURN_CODE LeaveMulticastGroup(UdpSocket * const sock, const struct ip_mreq *mreq);
RETURN_CODE StartMulticastTimers(UdpSocket *sock, uint32_t ipRangeIndex, struct sockaddr_in *addrIn);
RETURN_CODE GetNodeFromMemName(const char *name, uint32_t *connectNode, uint32_t *acceptNode);
RETURN_CODE GetMulticastIpFromMemName(const char *name, struct sockaddr *addr);
/**
 * @description: 收集fork时刻UDP组播状态相关的本端继承shm（各远程节点的状态表 g_multicastShms[] 中已映射项，
 *               以及本端状态表 g_statusTable 对应的 shm，含 name/len/addr），按name去重后动态写入 *shms，
 *               供子进程在 keep-mode 下逐个 ubsmem_shmem_map 原位重映射。
 *               仅遍历读取fork时的内存快照，不加锁（子进程为单线程副本）。
 * @param shms [out] 内部动态分配、无数量上限的 SHM 数组；返回后调用方必须 free() 释放。
 * @return uint32_t 实际写入的元素个数（*shms 为 NULL 表示无合法输入或个数为0）
 */
uint32_t UdpCollectMulticastInheritedShm(SHM **shms);

/**
 * @description: keep-mode 子进程重映射继承的 UDP 组播状态 shm 后，把实际重映射地址写回组播缓存：
 *               远程节点状态表（g_multicastShms[]，名 HLC_MULTICAST_STATUS_TABLE_<node>）与本端状态表
 *               （g_statusTable）。best-effort：无法识别的条目仅告警跳过；重映射失败（addr 已置空）的
 *               条目同步置空缓存，由后续 MulticastMapProc 防御性重建（见 docs/fork-support-design.md §4.6.5）。
 *               子进程为单线程副本，不加锁。
 * @param shms   [in] UdpCollectMulticastInheritedShm 收集、并经 UbsRemapInheritedShm 重映射的 SHM 数组
 * @param shmNum [in] shms 的元素个数
 */
void UdpReinitMulticastInheritedShm(const SHM *shms, uint32_t shmNum);
void ResetMulticastMapTimerState(void);
void UdpMcastResetLockAfterFork(void);
RETURN_CODE CreateMulticastStatusTable(void);
void DestroyMulticastStatusTable(void);
RETURN_CODE StartMulticastMapTimer(void);
void *MulticastNotifyProc(void *args);
void *MulticastConnect(void *args);
void MulticastConnectFree(void *args);
void ParamFreeProc(void *args);

#ifdef __cplusplus
}
#endif
#endif // UDP_MCAST_H_
