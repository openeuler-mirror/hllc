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

#ifndef UDP_UTILS_H_
#define UDP_UTILS_H_
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "udp_sock_def.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ACCEPT_RETRY 5
#define LISTENER_DESTROY_RETRY_INTERVAL 10 // us
/* listener销毁时等待对端detach的最长时间，避免对端未释放共享内存导致close永久阻塞 */
#define LISTENER_DESTROY_MAX_RETRY_INTERVAL_NS 1000000000ULL // 1s
#define ACCEPT_INTERVAL_NS 100000000 // 纳秒

RETURN_CODE InitUdpSocketRdList(UdpTrxRdlist *rdlist);
void DestroyUdpSocketRdlist(UdpTrxRdlist *rdlist);
RETURN_CODE InitUdpSocketTrxTable(UdpTrxTable *trxTable);
void DestroyUdpSocketTrxTable(UdpTrxTable *trxTable);
RETURN_CODE UdpAutoBind(UdpSocket *sock);
const struct sockaddr *GetValidAddress(UdpSocket * const udpSock, const struct sockaddr *destAddr);
UdpTrxComponent* GetTrxComponent(const UdpSocket *sock, const struct sockaddr *addr);
RETURN_CODE Index2Ip(uint32_t ipIndex, uint32_t portIndex, struct sockaddr *addr);
RETURN_CODE FillRdList(uint32_t ipIndex, uint32_t portIndex, const UdpSocket *sock, UdpTrxRdlist *rdList);
RETURN_CODE ConstructRdList(UdpSocket *sock, RdListType type);

/* 遍历活跃 component 哈希（内部加锁）。visitor 返回 true 表示提前停止。
 * 返回值：true 表示被 visitor 提前停止，false 表示遍历完成。 */
typedef bool (*UdpTrxActiveVisitor)(UdpTrxComponent *component, void *ctx);
bool UdpTrxActiveForeach(UdpTrxTable *trxTable, UdpTrxActiveVisitor visitor, void *ctx);
RETURN_CODE AddTrx(UdpSocket * const sock, const struct sockaddr *addr,
    UbrTrx * const trx, UDP_MULTICAST_PARAM multicastFlag);
RETURN_CODE UdpTrxConnect(UdpSocket * const udpSock, const char *remoteIpHex, const char *memName,
    UbrTrx **sockTrx, uint32_t shmNameFlag);
ssize_t FairRecv(UdpSocket * const udpSocket, uint8_t *buf, size_t size,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta, int flag, uint64_t endNs);
ssize_t FairRecvmsg(UdpSocket * const udpSocket, const struct iovec *iov, int iovcnt,
    struct sockaddr *srcAddr, socklen_t *addrLen, UdpRecvMeta *meta, int flag, uint64_t endNs);
RETURN_CODE GetRemoteAddrFromMemName(const char *name, const struct sockaddr *localAddr, struct sockaddr *addr,
    UDP_TRX_TYPE type);
RETURN_CODE CheckMemNameFormat(const char *name, UDP_TRX_TYPE type);
RETURN_CODE TryAccept(UbrListener *listener, UdpSocket * const udpSock,
    uint32_t maxTry, uint32_t multicastFlag);
bool IsPortReuse(UdpSocket * const sock, const struct sockaddr_in *addr, bool isLocal);
RETURN_CODE InitReusePorts(size_t portRangeSize);
void DestroyReusePorts(void);
void UdpUtilsResetLockAfterFork(void);

#ifdef __cplusplus
}
#endif
#endif // UDP_UTILS_H_
