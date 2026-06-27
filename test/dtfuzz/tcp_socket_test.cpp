/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <arpa/inet.h>
#include "gtest/gtest.h"
#include "secodeFuzz.h"
#include "hlc.h"
#include "hlc_config.h"
#include "tcp_mgr.h"
#include "socket_mgr.h"
#include "socket_def.h"
#include "ubr_mgr.h"
#include "statistics.h"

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

        uint32_t port = *(uint32_t *)DT_SetGetNumberRangeV3(0, g_hlcConfig->hlcMinPort, 0, 65535, (char *)"port");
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
