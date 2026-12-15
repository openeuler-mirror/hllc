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
#include <string.h>
#include <stdio.h>
#include <arpa/inet.h>
#include <sys/ioctl.h>
#include "gtest/gtest.h"
#include "secodeFuzz.h"
#include "hlc.h"
#include "hlc_config.h"
#include "tcp_mgr.h"
#include "socket_mgr.h"
#include "socket_def.h"
#include "ubr_mgr.h"
#include "statistics.h"
#include "sock_unix.h"

class DtfuzzTcpTest : public ::testing::Test {
public:
    DtfuzzTcpTest() {}
    virtual ~DtfuzzTcpTest() {}

    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }
};

TEST_F(DtfuzzTcpTest, TCP_CREATE_SOCKET_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_create_socket";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 0, 1023, (char *)"fd");
        int domain = AF_INET;
        int type = SOCK_STREAM;

        Socket *sock = NULL;
        TcpSocketCreate(&sock, fd, domain, type & ~SOCK_STREAM);
        TcpSocket *tcpSock = GET_TCP_SOCKET(sock);
        FREE_PTR(tcpSock);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_BIND_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_bind";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        uint32_t port = *(uint32_t *)DT_SetGetNumberRangeV3(0,
            g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 0, 65535, (char *)"port");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"addrAny");
        uint32_t nullAddr = *(uint32_t *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"nullAddr");

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_port = htons((uint16_t)port);
        if (addrAny == 1) {
            address.sin_addr.s_addr = htonl(INADDR_ANY);
        } else {
            inet_pton(AF_INET, g_hlcConfig->ip, &address.sin_addr);
        }

        const struct sockaddr *bindAddr = nullAddr ? NULL : (const struct sockaddr *)&address;
        socklen_t bindLen = sizeof(address);
        bind(fd, bindAddr, bindLen);

        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_CLOSE_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_close";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int socketType = *(int *)DT_SetGetNumberRangeV3(0, SOCKET_TYPE_TCP, SOCKET_TYPE_TCP, SOCKET_TYPE_TCP_CLIENT, (char *)"socketType");
        int fd = *(int *)DT_SetGetNumberRangeV3(1, 15, 0, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(2, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int domain = *(int *)DT_SetGetNumberRangeV3(3, AF_INET, AF_UNSPEC, AF_INET, (char *)"domain");
        int sflag = *(int *)DT_SetGetNumberRangeV3(4, 0, 0, 1, (char *)"sflag");

        if (fd < 0 || fd >= MAX_SOCKET_NUM) {
            continue;
        }

        TcpSocket *tcpSock = NULL;
        switch (socketType) {
            case SOCKET_TYPE_TCP_LISTEN: {
                TcpListenSocket *tcpListenSock = (TcpListenSocket*)calloc(1, sizeof(TcpListenSocket));
                tcpListenSock->listener = NULL;
                tcpSock = &tcpListenSock->sock;
                break;
            }
            case SOCKET_TYPE_TCP_SERVER:
            case SOCKET_TYPE_TCP_CLIENT: {
                TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
                tcpComSock->trx = NULL;
                ATOMIC_INIT(tcpComSock->closingCnt, 0);
                tcpSock = &tcpComSock->sock;
                break;
            }
            case SOCKET_TYPE_TCP:
                tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
                break;
        }
        tcpSock->sock.fd = fd;
        tcpSock->sock.type = (SOCKET_TYPE)socketType;
        tcpSock->sock.status = (SOCKET_STATUS)status;
        tcpSock->sock.domain = domain;
        tcpSock->sock.sflag = sflag;
        tcpSock->sock.bgErrno = 0;
        tcpSock->sock.closeFlag = 0;

        g_socketMgr.table[fd] = &tcpSock->sock;
        TcpSocketClose(tcpSock);

        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_LISTEN_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_listen";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 0, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int domain = *(int *)DT_SetGetNumberRangeV3(2, AF_INET, AF_UNSPEC, AF_INET, (char *)"domain");
        int sflag = *(int *)DT_SetGetNumberRangeV3(3, 0, 0, 1, (char *)"sflag");

        TcpSocket *tcpSock = (TcpSocket *)calloc(1, sizeof(TcpSocket));
        tcpSock->sock.fd = fd;
        tcpSock->sock.type = SOCKET_TYPE_TCP;
        tcpSock->sock.status = (SOCKET_STATUS)status;
        tcpSock->sock.domain = domain;
        tcpSock->sock.sflag = sflag;
        tcpSock->sock.bgErrno = 0;
        tcpSock->sock.closeFlag = 0;
        g_socketMgr.table[fd] = &tcpSock->sock;

        TcpListenSocketCreate(tcpSock);
        TcpSocket *curTcpSock = GET_TCP_SOCKET(g_socketMgr.table[fd]);
        TcpSocketClose(curTcpSock);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_CONNECT_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_connect";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        uint32_t port = *(uint32_t *)DT_SetGetNumberRangeV3(0,
            g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 0, 65535, (char *)"port");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"addrAny");
        uint32_t nullAddr = *(uint32_t *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"nullAddr");

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_port = htons((uint16_t)port);
        if (addrAny == 1) {
            address.sin_addr.s_addr = htonl(INADDR_ANY);
        } else {
            inet_pton(AF_INET, g_hlcConfig->ip, &address.sin_addr);
        }
        const struct sockaddr *addr = nullAddr ? NULL : (const struct sockaddr *)&address;
        socklen_t addrLen = sizeof(address);
        
        (void)connect(fd, addr, addrLen);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_ACCEPT_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_accept";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        uint32_t port = *(uint32_t *)DT_SetGetNumberRangeV3(0,
            g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 0, 65535, (char *)"port");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"addrAny");
        uint32_t nullAddr = *(uint32_t *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"nullAddr");

        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_port = htons((uint16_t)port);
        if (addrAny == 1) {
            address.sin_addr.s_addr = htonl(INADDR_ANY);
        } else {
            inet_pton(AF_INET, g_hlcConfig->ip, &address.sin_addr);
        }
        struct sockaddr *addr = nullAddr ? NULL : (struct sockaddr *)&address;
        socklen_t addrLen = sizeof(address);
        int type = SOCK_STREAM | SOCK_NONBLOCK;
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        listen(fd, 1);
        accept(fd, addr, &addrLen);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_SEND_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_send";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 3, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int domain = *(int *)DT_SetGetNumberRangeV3(2, AF_INET, AF_UNSPEC, AF_INET, (char *)"domain");
        int sflag = *(int *)DT_SetGetNumberRangeV3(3, 0, 0, 1, (char *)"sflag");
        int socketType = *(int *)DT_SetGetNumberRangeV3(4, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_CLIENT, (char *)"socketType");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(5, 0, 0, 1, (char *)"addrAny");
        int flagAny = *(int *)DT_SetGetNumberRangeV3(6, 0, 0, 1, (char *)"flagAny");

        if (status == SOCKET_STATUS_CONNECTING) {
            continue;
        }

        TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
        UbrTrx trx;
        trx.ubrTx.localTxEventQ.addr = NULL;
        trx.ubrTx.trxState = UBR_STATE_NONE;
        tcpComSock->trx = &trx;
        ATOMIC_INIT(tcpComSock->closingCnt, 0);
        tcpComSock->sock.sock.fd = fd;
        tcpComSock->sock.sock.type = (SOCKET_TYPE)socketType;
        tcpComSock->sock.sock.status = (SOCKET_STATUS)status;
        tcpComSock->sock.sock.domain = domain;
        tcpComSock->sock.sock.sflag = sflag;
        tcpComSock->sock.sock.bgErrno = 0;
        tcpComSock->sock.sock.closeFlag = 0;
        g_socketMgr.table[fd] = &tcpComSock->sock.sock;

        char buffer[64] = "fuzz_test";
        char *buf = (addrAny == 1) ? buffer : NULL;
        int flags = (flagAny == 1) ? MSG_DONTWAIT : 0;

        send(fd, buf, 64, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_RECV_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_recv";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 3, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int sflag = *(int *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"sflag");
        int socketType = *(int *)DT_SetGetNumberRangeV3(3, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_CLIENT, (char *)"socketType");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(4, 0, 0, 1, (char *)"addrAny");
        int flagAny = *(int *)DT_SetGetNumberRangeV3(5, 0, 0, 1, (char *)"flagAny");

        if (status == SOCKET_STATUS_CONNECTING) {
            continue;
        }

        TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
        UbrTrx trx;
        trx.ubrTx.localTxEventQ.addr = NULL;
        trx.ubrRx.localRxEventQ.addr = NULL;
        trx.ubrTx.trxState = UBR_STATE_NONE;
        tcpComSock->trx = &trx;
        ATOMIC_INIT(tcpComSock->closingCnt, 0);
        tcpComSock->sock.sock.fd = fd;
        tcpComSock->sock.sock.type = (SOCKET_TYPE)socketType;
        tcpComSock->sock.sock.status = (SOCKET_STATUS)status;
        tcpComSock->sock.sock.domain = AF_INET;
        tcpComSock->sock.sock.sflag = sflag;
        tcpComSock->sock.sock.bgErrno = 0;
        tcpComSock->sock.sock.closeFlag = 0;
        g_socketMgr.table[fd] = &tcpComSock->sock.sock;

        char buffer[64] = "fuzz_test";
        char *buf = (addrAny == 1) ? buffer : NULL;
        int flags = (flagAny == 1) ? MSG_DONTWAIT : 0;

        recv(fd, buf, 64, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_WRITEV_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_writev";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 3, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int domain = *(int *)DT_SetGetNumberRangeV3(2, AF_INET, AF_UNSPEC, AF_INET, (char *)"domain");
        int sflag = *(int *)DT_SetGetNumberRangeV3(3, 0, 0, 1, (char *)"sflag");
        int socketType = *(int *)DT_SetGetNumberRangeV3(4, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_CLIENT, (char *)"socketType");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(5, 0, 0, 1, (char *)"addrAny");

        if (status == SOCKET_STATUS_CONNECTING) {
            continue;
        }

        TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
        UbrTrx trx;
        trx.ubrTx.localTxEventQ.addr = NULL;
        trx.ubrTx.trxState = UBR_STATE_NONE;
        tcpComSock->trx = &trx;
        ATOMIC_INIT(tcpComSock->closingCnt, 0);
        tcpComSock->sock.sock.fd = fd;
        tcpComSock->sock.sock.type = (SOCKET_TYPE)socketType;
        tcpComSock->sock.sock.status = (SOCKET_STATUS)status;
        tcpComSock->sock.sock.domain = domain;
        tcpComSock->sock.sock.sflag = sflag;
        tcpComSock->sock.sock.bgErrno = 0;
        tcpComSock->sock.sock.closeFlag = 0;
        g_socketMgr.table[fd] = &tcpComSock->sock.sock;

        char buffer[64] = "fuzz_test";
        size_t nvec = 1;
        struct iovec vec[1];
        vec[0].iov_base = buffer;
        vec[0].iov_len = 64;
        struct iovec *buf = (addrAny == 1) ? vec : NULL;

        writev(fd, buf, nvec);
        close(fd);

    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_SOCKET_READV_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_socket_readv";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = *(int *)DT_SetGetNumberRangeV3(0, 15, 3, 1023, (char *)"fd");
        int status = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_CLOSED, (char *)"status");
        int sflag = *(int *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"sflag");
        int socketType = *(int *)DT_SetGetNumberRangeV3(3, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_TCP_CLIENT, (char *)"socketType");
        uint32_t addrAny = *(uint32_t *)DT_SetGetNumberRangeV3(4, 0, 0, 1, (char *)"addrAny");
        int flagAny = *(int *)DT_SetGetNumberRangeV3(5, 0, 0, 1, (char *)"flagAny");

        if (status == SOCKET_STATUS_CONNECTING) {
            continue;
        }

        TcpComSocket *tcpComSock = (TcpComSocket*)calloc(1, sizeof(TcpComSocket));
        UbrTrx trx;
        trx.ubrTx.localTxEventQ.addr = NULL;
        trx.ubrRx.localRxEventQ.addr = NULL;
        trx.ubrTx.trxState = UBR_STATE_NONE;
        tcpComSock->trx = &trx;
        ATOMIC_INIT(tcpComSock->closingCnt, 0);
        tcpComSock->sock.sock.fd = fd;
        tcpComSock->sock.sock.type = (SOCKET_TYPE)socketType;
        tcpComSock->sock.sock.status = (SOCKET_STATUS)status;
        tcpComSock->sock.sock.domain = AF_INET;
        tcpComSock->sock.sock.sflag = sflag;
        tcpComSock->sock.sock.bgErrno = 0;
        tcpComSock->sock.sock.closeFlag = 0;
        g_socketMgr.table[fd] = &tcpComSock->sock.sock;

        char buffer[64] = "fuzz_test";
        size_t nvec = 1;
        struct iovec vec[1];
        vec[0].iov_base = buffer;
        vec[0].iov_len = 64;
        struct iovec *buf = (addrAny == 1) ? vec : NULL;

        readv(fd, buf, nvec);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_EPOLL_CREATE_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_epoll_create";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int size = *(int *)DT_SetGetNumberRangeV3(0, 1, -1, 1, (char *)"size");
        int fd = epoll_create(size);
        if (fd > 0) {
            close(fd);
        }
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_EPOLL_CTL_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_epoll_ctl";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int epfdFlag = *(int *)DT_SetGetNumberRangeV3(0, 0, 0, 1, (char *)"epfdFlag");
        int fdFlag = *(int *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"fdFlag");
        int fd = *(int *)DT_SetGetNumberRangeV3(2, 3, 3, 1023, (char *)"fd");
        int op = *(int *)DT_SetGetNumberRangeV3(3, EPOLL_CTL_ADD, EPOLL_CTL_ADD, EPOLL_CTL_MOD, (char *)"op");
        int eventFlag = *(int *)DT_SetGetNumberRangeV3(4, 0, 0, 1, (char *)"eventFlag");

        int epfd = (epfdFlag == 1 ? epoll_create(1) : sys_epoll_create(1));
        Socket sock;
        sock.fd = fd;
        g_socketMgr.table[fd] = (fdFlag == 1 ? &sock : NULL);
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        struct epoll_event *event = (eventFlag == 1 ? &ev : NULL);

        epoll_ctl(epfd, op, fd, event);
        if (epfdFlag == 1) {
            close(epfd);
        }
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_EPOLL_WAIT_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_epoll_wait";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int epfdFlag = *(int *)DT_SetGetNumberRangeV3(0, 0, 0, 1, (char *)"epfdFlag");
        int timeout = *(int *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"timeout");

        int epfd = (epfdFlag == 1 ? epoll_create(1) : sys_epoll_create(1));
        struct epoll_event event[4];

        epoll_wait(epfd, event, 4, timeout);
        if (epfdFlag == 1) {
            close(epfd);
        }
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_POLL_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_poll";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fdsFlag = *(int *)DT_SetGetNumberRangeV3(0, 0, 0, 1, (char *)"fdsFlag");
        int timeout = *(int *)DT_SetGetNumberRangeV3(1, 0, 0, 1, (char *)"timeout");
        int socketType = *(int *)DT_SetGetNumberRangeV3(2, SOCKET_TYPE_TCP_SERVER, SOCKET_TYPE_EPOLL, SOCKET_TYPE_UDP, (char *)"socketType");

        int fd = 5;
        Socket sock;
        sock.fd = fd;
        sock.type = (SOCKET_TYPE)socketType;
        sock.status = SOCKET_STATUS_CLOSING;
        g_socketMgr.table[fd] = &sock;

        struct pollfd ev[2];
        ev[0].fd = sys_socket(AF_INET, SOCK_STREAM, 0);
        ev[0].events = POLLIN;
        ev[1].fd = fd;
        ev[1].events = POLLIN;
        struct pollfd *fds = (fdsFlag == 1 ? ev : NULL);

        poll(fds, 2, timeout);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_GETSOCKNAME_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_getsockname";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fdsFlag = *(int *)DT_SetGetNumberRangeV3(0, 0, 0, 1, (char *)"fdsFlag");
        int sockStatus = *(int *)DT_SetGetNumberRangeV3(1, SOCKET_STATUS_BIND, SOCKET_STATUS_CREATED, SOCKET_STATUS_BIND, (char *)"sockStatus");
        int addrFlag = *(int *)DT_SetGetNumberRangeV3(2, 0, 0, 1, (char *)"addrFlag");
        int addrlenFlag = *(int *)DT_SetGetNumberRangeV3(3, 0, 0, 1, (char *)"addrlenFlag");

        int fd = 5;
        Socket sock;
        sock.fd = fd;
        sock.status = (SOCKET_STATUS)sockStatus;
        struct sockaddr_in localAddr;
        localAddr.sin_family = AF_INET;
        localAddr.sin_port = htons(34256);
        localAddr.sin_addr.s_addr = inet_addr("127.0.0.1"); // 服务器IP地址;
        sock.localAddr = *(struct sockaddr*)&localAddr;
        socklen_t len = sizeof(struct sockaddr_in);
        g_socketMgr.table[fd] = &sock;

        struct sockaddr *addr = (addrFlag == 1 ? (struct sockaddr*)&localAddr : NULL);
        socklen_t *addrLen = (addrlenFlag == 1 ? &len : NULL);
        getsockname(fd, addr, addrLen);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_FCNTL_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_ioctl";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        int flags = fcntl(fd, F_GETFL);
        flags |= O_NONBLOCK;
        fcntl(fd, F_SETFL, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzTcpTest, TCP_IOCTL_DTFUZZ) {
    char corpusPath[] = "./corpus/tcp_ioctl";
    DT_FUZZ_START(0, 1000000, corpusPath, 0)
    {
        printf("\r%d", fuzzSeed + fuzzi);

        int fd = socket(AF_INET, SOCK_STREAM, 0);
         int flags = 1;
        int ret = ioctl(fd, FIONBIO, &flags);
        close(fd);
    }
    DT_FUZZ_END()
}
