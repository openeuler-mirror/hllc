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

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <chrono>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "gtest/gtest.h"
#include "securec.h"
#include "log.h"
#include "hlc.h"
#include "common.h"
#include "stub.h"
#include "socket_def.h"
#include "socket_mgr.h"
#include "tcp_socket_def.h"
#include "udp_mgr.h"
#include "udp_sock_def.h"
#include "udp_utils.h"
#include "ubr_trx.h"

#define TIMEOUT_TEST_BUF_LEN     16
#define TIMEOUT_TEST_RCV_US      60000   /* 60ms 超时, 控制用例耗时 */
#define TIMEOUT_MIN_ELAPSED_MS   40      /* 超时返回的最小耗时(留调度余量) */

/* 等效于 socket_intercept_test.cpp 的 CloseSocketFd, 独立命名避免链接符号冲突 */
static void TimeoutTestCloseFd(int fd)
{
    sys_close(fd);
    if (fd < 0 || fd >= g_socketMgr.capacity) {
        return;
    }
    Socket *sock = g_socketMgr.table[fd];
    g_socketMgr.table[fd] = NULL;
    if (sock == NULL) {
        return;
    }
    switch (sock->type) {
        case SOCKET_TYPE_TCP:
            free(GET_TCP_SOCKET(sock));
            break;
        case SOCKET_TYPE_TCP_SERVER:
            free(GET_TCP_SOCKET(sock));
            break;
        case SOCKET_TYPE_TCP_CLIENT:
            free(GET_TCP_COM_SOCKET(sock));
            break;
        case SOCKET_TYPE_TCP_LISTEN:
            free(GET_TCP_LISTEN_SOCKET(sock));
            break;
        default:
            free(sock); // 其余类型直接释放, 避免泄漏
    }
}

class SocketTimeoutTest : public ::testing::Test {
public:
    SocketTimeoutTest() {}
    virtual ~SocketTimeoutTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

static uint64_t SteadyNowNs()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

/* ---------------- 内联辅助函数: SockTimeoutEndNs/SockIsTimeoutExpired/IsSocketNonBlock ---------------- */

/* 场景: timeout为NULL或{0,0}表示未设置超时; 预期: 截止时间返回0(无限阻塞) */
TEST_F(SocketTimeoutTest, SOCK_TIMEOUT_TEST_END_NS_ZERO)
{
    struct timeval zeroTv = {0, 0};
    EXPECT_EQ(SockTimeoutEndNs(NULL), 0U);
    EXPECT_EQ(SockTimeoutEndNs(&zeroTv), 0U);
}

/* 场景: 设置非0超时; 预期: 截止时间=当前时间+超时时长(纳秒), 换算使用 SEC_TO_NSEC/USEC_TO_NSEC */
TEST_F(SocketTimeoutTest, SOCK_TIMEOUT_TEST_END_NS_VALUE)
{
    struct timeval tv = {2, 500000}; // 2.5s
    uint64_t now = SteadyNowNs();
    uint64_t endNs = SockTimeoutEndNs(&tv);
    EXPECT_GE(endNs, now + (uint64_t)2 * SEC_TO_NSEC + (uint64_t)500000 * USEC_TO_NSEC);
    EXPECT_LE(endNs, now + (uint64_t)4 * SEC_TO_NSEC); // 粗上界, 防止异常大值

    struct timeval usOnly = {0, 1000}; // 1ms
    now = SteadyNowNs();
    endNs = SockTimeoutEndNs(&usOnly);
    EXPECT_GE(endNs, now + (uint64_t)1000 * USEC_TO_NSEC);
}

/* 场景: 未设置超时(endNs=0)永不超时; 截止前不超时; 睡眠过截止时间后超时 */
TEST_F(SocketTimeoutTest, SOCK_TIMEOUT_TEST_IS_EXPIRED)
{
    EXPECT_FALSE(SockIsTimeoutExpired(0)); // 未设置超时

    uint64_t endNs = SteadyNowNs() + 2 * MSEC_TO_NSEC; // 2ms后超时
    EXPECT_FALSE(SockIsTimeoutExpired(endNs));
    usleep(3000); // 3ms, 越过截止时间
    EXPECT_TRUE(SockIsTimeoutExpired(endNs));

    EXPECT_TRUE(SockIsTimeoutExpired(1)); // 已过期的历史时间点
}

/* 场景: UbrRx阻塞收包超时判定: recvEndNs为0不超时, 已过截止时间超时, 未到截止时间不超时 */
TEST_F(SocketTimeoutTest, UBR_TRX_RECV_TIMEOUT_EXPIRED)
{
    UbrTrx trx;
    (void)memset_s(&trx, sizeof(trx), 0, sizeof(trx));
    EXPECT_FALSE(SockIsTimeoutExpired(trx.ubrRx.recvEndNs)); // recvEndNs==0, 未设置超时

    trx.ubrRx.recvEndNs = SteadyNowNs() + 2 * MSEC_TO_NSEC; // 2ms后到期
    EXPECT_FALSE(SockIsTimeoutExpired(trx.ubrRx.recvEndNs));
    usleep(3000); // 越过截止时间
    EXPECT_TRUE(SockIsTimeoutExpired(trx.ubrRx.recvEndNs));

    trx.ubrRx.recvEndNs = 1; // 已过期的历史时间点
    EXPECT_TRUE(SockIsTimeoutExpired(trx.ubrRx.recvEndNs));
}

/* 场景: MSG_DONTWAIT/SOCK_NONBLOCK 组合判定非阻塞; 其他flags(如MSG_PEEK)不算非阻塞 */
TEST_F(SocketTimeoutTest, SOCK_TIMEOUT_TEST_IS_SOCKET_NONBLOCK)
{
    EXPECT_FALSE(IsSocketNonBlock(0, 0));
    EXPECT_FALSE(IsSocketNonBlock(MSG_PEEK, 0));       // MSG_PEEK不影响阻塞语义
    EXPECT_TRUE(IsSocketNonBlock(MSG_DONTWAIT, 0));    // 接口flag指定非阻塞
    EXPECT_TRUE(IsSocketNonBlock(0, SOCK_NONBLOCK));   // socket创建时指定非阻塞
    EXPECT_TRUE(IsSocketNonBlock(MSG_DONTWAIT, SOCK_NONBLOCK));
}

/* ---------------- setsockopt/getsockopt SO_RCVTIMEO/SO_SNDTIMEO 拦截路径 ---------------- */

/* 场景: TCP socket设置合法收/发超时; 预期: set返回0, get回读值与设置值一致, optlen被修正为timeval大小 */
TEST_F(SocketTimeoutTest, SETSOCKOPT_TIMEOUT_VALID_AND_GET)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    // 未设置前默认值为{0,0}
    struct timeval tv = {1, 1};
    socklen_t optlen = sizeof(tv);
    errno = 0;
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, &optlen), 0);
    EXPECT_EQ(optlen, (socklen_t)sizeof(struct timeval));
    EXPECT_EQ(tv.tv_sec, 0);
    EXPECT_EQ(tv.tv_usec, 0);

    // 设置接收超时并回读
    tv.tv_sec = 2;
    tv.tv_usec = 500000;
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);
    struct timeval getTv = {0, 0};
    optlen = sizeof(getTv);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &getTv, &optlen), 0);
    EXPECT_EQ(getTv.tv_sec, 2);
    EXPECT_EQ(getTv.tv_usec, 500000);
    EXPECT_EQ(optlen, (socklen_t)sizeof(struct timeval));

    // 设置发送超时并回读
    tv.tv_sec = 1;
    tv.tv_usec = 250000;
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)), 0);
    optlen = sizeof(getTv);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &getTv, &optlen), 0);
    EXPECT_EQ(getTv.tv_sec, 1);
    EXPECT_EQ(getTv.tv_usec, 250000);

    TimeoutTestCloseFd(fd);
}

/* 场景: 非法参数(空指针/长度不足/负值/usec溢出); 预期: 返回-1且errno=EINVAL, 已保存的有效值不被破坏 */
TEST_F(SocketTimeoutTest, SETSOCKOPT_TIMEOUT_INVALID_PARAMS)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    // 先设置一个有效值, 后续非法设置不应覆盖它
    struct timeval tv = {1, 0};
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    // option_value为NULL
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, NULL, sizeof(tv)), -1);
    EXPECT_EQ(errno, EINVAL);

    // option_len小于sizeof(struct timeval)
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(int)), -1);
    EXPECT_EQ(errno, EINVAL);

    // tv_sec为负
    struct timeval badTv = {-1, 0};
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &badTv, sizeof(badTv)), -1);
    EXPECT_EQ(errno, EINVAL);

    // tv_usec为负
    badTv.tv_sec = 0;
    badTv.tv_usec = -1;
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &badTv, sizeof(badTv)), -1);
    EXPECT_EQ(errno, EINVAL);

    // tv_usec >= 1秒
    badTv.tv_usec = SEC_TO_USEC;
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &badTv, sizeof(badTv)), -1);
    EXPECT_EQ(errno, EINVAL);

    // 非法设置后, 之前的有效值保持不变
    struct timeval getTv = {0, 0};
    socklen_t optlen = sizeof(getTv);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &getTv, &optlen), 0);
    EXPECT_EQ(getTv.tv_sec, 1);
    EXPECT_EQ(getTv.tv_usec, 0);

    TimeoutTestCloseFd(fd);
}

/* 场景: getsockopt读取超时的optlen不足; 预期: 返回-1 */
TEST_F(SocketTimeoutTest, GETSOCKOPT_TIMEOUT_OPTLEN_TOO_SMALL)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GT(fd, 0);

    struct timeval tv = {0, TIMEOUT_TEST_RCV_US};
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    struct timeval getTv = {0, 0};
    socklen_t optlen = sizeof(int); // 4字节 < sizeof(struct timeval)
    errno = 0;
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &getTv, &optlen), -1);

    TimeoutTestCloseFd(fd);
}

/* 场景: UDP socket设置超时; 预期: 拦截层走UdpSetSockOpt透传后仍记录成功, 可回读 */
TEST_F(SocketTimeoutTest, SETSOCKOPT_TIMEOUT_ON_UDP_SOCKET)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);
    EXPECT_EQ(g_socketMgr.table[fd]->type, SOCKET_TYPE_UDP);

    struct timeval tv = {0, TIMEOUT_TEST_RCV_US};
    errno = 0;
    EXPECT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    struct timeval getTv = {9, 9};
    socklen_t optlen = sizeof(getTv);
    EXPECT_EQ(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &getTv, &optlen), 0);
    EXPECT_EQ(getTv.tv_sec, 0);
    EXPECT_EQ(getTv.tv_usec, TIMEOUT_TEST_RCV_US);

    close(fd);
}

/* ---------------- UDP socket 打桩: 与 udp_test.cpp 一致的替换函数(独立命名避免符号冲突) ---------------- */

static UbrListener *STT_UbrListenerCreate(const char *listenerName, const uint32_t fd)
{
    UNREFERENCE_PARAM(listenerName);
    UNREFERENCE_PARAM(fd);
    return (UbrListener *)calloc(1, sizeof(UbrListener));
}

static RETURN_CODE STT_UbrListenerDestroy(UbrListener *listener)
{
    if (listener != NULL) {
        free(listener);
        return HLC_OK;
    }
    return HLC_ERR;
}

static RETURN_CODE STT_UbrListenerAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type)
{
    UNREFERENCE_PARAM(listener);
    UNREFERENCE_PARAM(fd);
    UNREFERENCE_PARAM(type);
    *ubrTrxPtr = (UbrTrx *)calloc(1, sizeof(UbrTrx));
    (void)strcpy_s((*ubrTrxPtr)->remoteShm.name, sizeof((*ubrTrxPtr)->remoteShm.name), "HLC_7F000001:C380_7F000001:C382_S");
    return HLC_OK;
}

static RETURN_CODE STT_UbrTrxClose(UbrTrx *trx)
{
    if (trx != NULL) {
        free(trx);
        return HLC_OK;
    }
    return HLC_ERR;
}

/* 填充固定内容的打桩收包, 验证flags透传不影响数据接收 */
static ssize_t STT_UbrTrxRecvmsgFill(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    UNREFERENCE_PARAM(trx);
    static const char fillData[] = "STT_PEEK_MSG";
    if (iovcnt <= 0 || iov == NULL || iov[0].iov_base == NULL) {
        return HLC_ERR;
    }
    size_t copyLen = strlen(fillData);
    if (copyLen > iov[0].iov_len) {
        copyLen = iov[0].iov_len;
    }
    (void)memcpy_s(iov[0].iov_base, iov[0].iov_len, fillData, copyLen);
    return (ssize_t)copyLen;
}

/* recvmsg填充内容, 供FairRecv直接打桩使用 */
static int STT_UbrTrxRecvRetry(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    UNREFERENCE_PARAM(bufLen);
    return HLC_RETRY; // trx存在但无数据
}

static ssize_t STT_UbrTrxRecvmsgRetry(UbrTrx *trx, const struct iovec *iov, int iovcnt)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(iov);
    UNREFERENCE_PARAM(iovcnt);
    return HLC_RETRY; // trx存在但无数据
}

static int STT_UbrTrxRecvSuccess(UbrTrx *trx, void *buf, uint32_t bufLen)
{
    UNREFERENCE_PARAM(trx);
    UNREFERENCE_PARAM(buf);
    return (int)bufLen;
}

/* ---------------- recvfrom/recvmsg flags 行为(走HLC拦截真实路径, UDP socket无建链时) ---------------- */

/* 场景: 无建链socket以MSG_DONTWAIT调用recvfrom; 预期: 立即返回-1且errno=EAGAIN(flags触发非阻塞分支) */
TEST_F(SocketTimeoutTest, RECVFROM_MSG_DONTWAIT_NO_CONNECTION)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, STT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, STT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, STT_UbrListenerAccept);
    stub.set(UbrTrxClose, STT_UbrTrxClose);

    struct sockaddr_in localAddr;
    (void)memset_s(&localAddr, sizeof(localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(50052);
    localAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    errno = 0;
    EXPECT_EQ(recvfrom(fd, buf, sizeof(buf), MSG_DONTWAIT, NULL, NULL), -1);
    EXPECT_EQ(errno, EAGAIN);

    close(fd); // 在打桩有效期内关闭socket, 走打桩的清理路径

    stub.reset(UbrListenerCreate);
    stub.reset(UbrListenerDestroy);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}

/* 场景: 无建链socket设置SO_RCVTIMEO后阻塞recvfrom; 预期: 超时后返回-1且errno=EAGAIN, 耗时>=超时时长 */
TEST_F(SocketTimeoutTest, RECVFROM_RCVTIMEO_TIMEOUT)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, STT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, STT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, STT_UbrListenerAccept);
    stub.set(UbrTrxClose, STT_UbrTrxClose);

    struct sockaddr_in localAddr;
    (void)memset_s(&localAddr, sizeof(localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(50053);
    localAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    struct timeval tv = {0, TIMEOUT_TEST_RCV_US}; // 60ms
    ASSERT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    errno = 0;
    uint64_t start = SteadyNowNs();
    EXPECT_EQ(recvfrom(fd, buf, sizeof(buf), 0, NULL, NULL), -1);
    uint64_t elapsedMs = (SteadyNowNs() - start) / MSEC_TO_NSEC;
    EXPECT_EQ(errno, EAGAIN);
    EXPECT_GE(elapsedMs, TIMEOUT_MIN_ELAPSED_MS); // 确认是超时返回而非立即返回
    EXPECT_LT(elapsedMs, 5000);                   // 防御性上界

    close(fd); // 在打桩有效期内关闭socket, 走打桩的清理路径

    stub.reset(UbrListenerCreate);
    stub.reset(UbrListenerDestroy);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}

/* 场景: 无建链socket以MSG_DONTWAIT调用recvmsg; 预期: 立即返回-1且errno=EAGAIN */
TEST_F(SocketTimeoutTest, RECVMSG_MSG_DONTWAIT_NO_CONNECTION)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, STT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, STT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, STT_UbrListenerAccept);
    stub.set(UbrTrxClose, STT_UbrTrxClose);

    struct sockaddr_in localAddr;
    (void)memset_s(&localAddr, sizeof(localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(50054);
    localAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    struct msghdr hdr;
    (void)memset_s(&hdr, sizeof(hdr), 0, sizeof(hdr));
    struct iovec iov[1];
    iov[0].iov_base = buf;
    iov[0].iov_len = sizeof(buf);
    hdr.msg_iov = iov;
    hdr.msg_iovlen = 1;

    errno = 0;
    EXPECT_EQ(recvmsg(fd, &hdr, MSG_DONTWAIT), -1);
    EXPECT_EQ(errno, EAGAIN);

    close(fd); // 在打桩有效期内关闭socket, 走打桩的清理路径

    stub.reset(UbrListenerCreate);
    stub.reset(UbrListenerDestroy);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}

/* 场景: 无建链socket设置SO_RCVTIMEO后阻塞recvmsg; 预期: 超时后返回-1且errno=EAGAIN, 耗时>=超时时长 */
TEST_F(SocketTimeoutTest, RECVMSG_RCVTIMEO_TIMEOUT)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, STT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, STT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, STT_UbrListenerAccept);
    stub.set(UbrTrxClose, STT_UbrTrxClose);

    struct sockaddr_in localAddr;
    (void)memset_s(&localAddr, sizeof(localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(50055);
    localAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    struct timeval tv = {0, TIMEOUT_TEST_RCV_US}; // 60ms
    ASSERT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    struct msghdr hdr;
    (void)memset_s(&hdr, sizeof(hdr), 0, sizeof(hdr));
    struct iovec iov[1];
    iov[0].iov_base = buf;
    iov[0].iov_len = sizeof(buf);
    hdr.msg_iov = iov;
    hdr.msg_iovlen = 1;

    errno = 0;
    uint64_t start = SteadyNowNs();
    EXPECT_EQ(recvmsg(fd, &hdr, 0), -1);
    uint64_t elapsedMs = (SteadyNowNs() - start) / MSEC_TO_NSEC;
    EXPECT_EQ(errno, EAGAIN);
    EXPECT_GE(elapsedMs, TIMEOUT_MIN_ELAPSED_MS);
    EXPECT_LT(elapsedMs, 5000);

    close(fd); // 在打桩有效期内关闭socket, 走打桩的清理路径

    stub.reset(UbrListenerCreate);
    stub.reset(UbrListenerDestroy);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}

/* 场景: 建链成功后以MSG_PEEK调用recvmsg; 预期: flags透传不影响正常收包, 返回数据内容正确 */
TEST_F(SocketTimeoutTest, RECVMSG_MSG_PEEK_WITH_DATA)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GT(fd, 0);

    Stub stub;
    stub.set(UbrListenerCreate, STT_UbrListenerCreate);
    stub.set(UbrListenerDestroy, STT_UbrListenerDestroy);
    stub.set(UbrListenerAccept, STT_UbrListenerAccept);
    stub.set(UbrTrxClose, STT_UbrTrxClose);
    stub.set(UbrTrxRecvmsg, STT_UbrTrxRecvmsgFill);

    struct sockaddr_in localAddr;
    (void)memset_s(&localAddr, sizeof(localAddr), 0, sizeof(localAddr));
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(50056);
    localAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
    ASSERT_EQ(bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr)), 0);

    // 设置2秒兜底超时, 防止数据不可达阻塞用例
    struct timeval tv = {2, 0};
    ASSERT_EQ(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0);

    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    struct msghdr hdr;
    (void)memset_s(&hdr, sizeof(hdr), 0, sizeof(hdr));
    struct iovec iov[1];
    iov[0].iov_base = buf;
    iov[0].iov_len = sizeof(buf);
    hdr.msg_iov = iov;
    hdr.msg_iovlen = 1;

    errno = 0;
    ssize_t retSize = recvmsg(fd, &hdr, MSG_PEEK);
    ASSERT_GT(retSize, 0) << "recvmsg(MSG_PEEK) should return data, got " << retSize << " errno=" << errno;
    EXPECT_EQ(memcmp(buf, "STT_PEEK_MSG", strlen("STT_PEEK_MSG")), 0); // 数据内容级校验

    stub.reset(UbrTrxRecvmsg);
    close(fd); // 在打桩有效期内关闭socket, 走打桩的清理路径

    stub.reset(UbrListenerCreate);
    stub.reset(UbrListenerDestroy);
    stub.reset(UbrListenerAccept);
    stub.reset(UbrTrxClose);
}

/* ---------------- FairRecv/FairRecvmsg 的flags与超时分支(直接调用, 构造最小UdpSocket) ---------------- */

/* 构造零初始化的最小UdpSocket: version/lastVersion一致, rdlist可控 */
static UdpSocket *AllocTestUdpSocket(void)
{
    UdpSocket *udpSock = (UdpSocket *)calloc(1, sizeof(UdpSocket));
    if (udpSock == NULL) {
        return NULL;
    }
    udpSock->sock.fd = 1;
    udpSock->sock.type = SOCKET_TYPE_UDP;
    udpSock->sock.status = SOCKET_STATUS_CONNECTED;
    udpSock->trxTable.version = 1;
    udpSock->trxTable.lastVersion = 1;
    return udpSock;
}

/* 场景: FairRecv在无trx时: MSG_DONTWAIT立即EAGAIN; 阻塞+超时在到期后EAGAIN; 有trx无数据时MSG_DONTWAIT返回EAGAIN; 正常收包返回长度 */
TEST_F(SocketTimeoutTest, FAIRRECV_FLAGS_AND_TIMEOUT)
{
    UdpSocket *udpSock = AllocTestUdpSocket();
    ASSERT_NE(udpSock, nullptr);
    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};

    // 1. rdlist为空 + MSG_DONTWAIT -> 立即EAGAIN(flags分支)
    errno = 0;
    EXPECT_EQ(FairRecv(udpSock, buf, sizeof(buf), NULL, NULL, NULL, MSG_DONTWAIT, 0), -1);
    EXPECT_EQ(errno, EAGAIN);

    // 2. rdlist为空 + 阻塞 + 50ms超时 -> 到期后EAGAIN(超时分支)
    errno = 0;
    uint64_t endNs = SteadyNowNs() + 50 * MSEC_TO_NSEC;
    uint64_t start = SteadyNowNs();
    EXPECT_EQ(FairRecv(udpSock, buf, sizeof(buf), NULL, NULL, NULL, 0, endNs), -1);
    EXPECT_EQ(errno, EAGAIN);
    EXPECT_GE((SteadyNowNs() - start) / MSEC_TO_NSEC, TIMEOUT_MIN_ELAPSED_MS);

    // 挂上一个trx组件, 覆盖"存在trx但无数据"分支
    UdpRdListComponent comp;
    (void)memset_s(&comp, sizeof(comp), 0, sizeof(comp));
    UbrTrx fakeTrx;
    (void)memset_s(&fakeTrx, sizeof(fakeTrx), 0, sizeof(fakeTrx));
    comp.trx = &fakeTrx;
    udpSock->rdlist.components = &comp;
    udpSock->rdlist.size = 1;
    udpSock->rdlist.statIdx = 0;

    Stub stub;
    stub.set(UbrTrxRecv, STT_UbrTrxRecvRetry);

    // 3. 存在trx无数据 + MSG_DONTWAIT -> EAGAIN(非阻塞全轮转完返回分支)
    errno = 0;
    EXPECT_EQ(FairRecv(udpSock, buf, sizeof(buf), NULL, NULL, NULL, MSG_DONTWAIT, 0), -1);
    EXPECT_EQ(errno, EAGAIN);

    // 4. 存在trx无数据 + 阻塞 + 超时 -> 到期后EAGAIN
    errno = 0;
    endNs = SteadyNowNs() + 50 * MSEC_TO_NSEC;
    EXPECT_EQ(FairRecv(udpSock, buf, sizeof(buf), NULL, NULL, NULL, 0, endNs), -1);
    EXPECT_EQ(errno, EAGAIN);

    stub.reset(UbrTrxRecv);

    // 5. 存在trx有数据 -> 返回长度且推进statIdx(成功路径)
    stub.set(UbrTrxRecv, STT_UbrTrxRecvSuccess);
    EXPECT_EQ(FairRecv(udpSock, buf, sizeof(buf), NULL, NULL, NULL, MSG_PEEK, 0), (ssize_t)TIMEOUT_TEST_BUF_LEN);
    EXPECT_EQ(udpSock->rdlist.statIdx, 0U); // (0+1)%1 == 0
    stub.reset(UbrTrxRecv);

    free(udpSock);
}

/* 场景: FairRecvmsg的超时与flags分支; 存在trx无数据时MSG_DONTWAIT返回EAGAIN; 有数据时flags不影响收包 */
TEST_F(SocketTimeoutTest, FAIRRECVMSG_FLAGS_AND_TIMEOUT)
{
    UdpSocket *udpSock = AllocTestUdpSocket();
    ASSERT_NE(udpSock, nullptr);

    struct iovec iov[1];
    uint8_t buf[TIMEOUT_TEST_BUF_LEN] = {0};
    iov[0].iov_base = buf;
    iov[0].iov_len = sizeof(buf);
    socklen_t addrLen = 0;

    // 1. rdlist为空 + MSG_DONTWAIT -> 立即EAGAIN
    errno = 0;
    EXPECT_EQ(FairRecvmsg(udpSock, iov, 1, NULL, &addrLen, NULL, MSG_DONTWAIT, 0), -1);
    EXPECT_EQ(errno, EAGAIN);

    // 2. rdlist为空 + 阻塞 + 超时 -> 到期后EAGAIN
    errno = 0;
    uint64_t endNs = SteadyNowNs() + 50 * MSEC_TO_NSEC;
    EXPECT_EQ(FairRecvmsg(udpSock, iov, 1, NULL, &addrLen, NULL, 0, endNs), -1);
    EXPECT_EQ(errno, EAGAIN);

    // 挂上一个trx组件
    UdpRdListComponent comp;
    (void)memset_s(&comp, sizeof(comp), 0, sizeof(comp));
    UbrTrx fakeTrx;
    (void)memset_s(&fakeTrx, sizeof(fakeTrx), 0, sizeof(fakeTrx));
    comp.trx = &fakeTrx;
    udpSock->rdlist.components = &comp;
    udpSock->rdlist.size = 1;
    udpSock->rdlist.statIdx = 0;

    Stub stub;
    stub.set(UbrTrxRecvmsg, STT_UbrTrxRecvmsgRetry);

    // 3. 存在trx无数据 + MSG_DONTWAIT -> EAGAIN
    errno = 0;
    EXPECT_EQ(FairRecvmsg(udpSock, iov, 1, NULL, &addrLen, NULL, MSG_DONTWAIT, 0), -1);
    EXPECT_EQ(errno, EAGAIN);

    // 4. 存在trx无数据 + 阻塞 + 超时 -> 到期后EAGAIN
    errno = 0;
    endNs = SteadyNowNs() + 50 * MSEC_TO_NSEC;
    EXPECT_EQ(FairRecvmsg(udpSock, iov, 1, NULL, &addrLen, NULL, 0, endNs), -1);
    EXPECT_EQ(errno, EAGAIN);

    stub.reset(UbrTrxRecvmsg);

    // 5. 存在trx有数据(MSG_PEEK) -> 返回数据且内容正确
    stub.set(UbrTrxRecvmsg, STT_UbrTrxRecvmsgFill);
    (void)memset_s(buf, sizeof(buf), 0, sizeof(buf));
    EXPECT_EQ(FairRecvmsg(udpSock, iov, 1, NULL, &addrLen, NULL, MSG_PEEK, 0),
        (ssize_t)strlen("STT_PEEK_MSG"));
    EXPECT_EQ(memcmp(buf, "STT_PEEK_MSG", strlen("STT_PEEK_MSG")), 0);
    stub.reset(UbrTrxRecvmsg);

    free(udpSock);
}
