/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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
#include "dtfuzz_common.h"

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_TCP_ADV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_tcp_adv";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_in addr;
        FillAddr(&addr, AF_INET, FuzzPort(0), false);
        (void)bind(fd, (const struct sockaddr *)&addr, sizeof(addr));

        int conflictFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (conflictFd >= 0) {
            (void)bind(conflictFd, (const struct sockaddr *)&addr, sizeof(addr));
            close(conflictFd);
        }

        (void)listen(fd, FuzzInt(1, 8, -1, 1024, "backlog"));
        (void)accept(fd, NULL, NULL);

        struct sockaddr_storage peerStorage;
        socklen_t peerLen = sizeof(peerStorage);
        (void)accept(fd, (struct sockaddr *)&peerStorage, &peerLen);

        int how = FuzzInt(2, SHUT_RDWR, 0, 3, "how");
        (void)shutdown(fd, how);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- shutdown ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_TCP_DATA_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_tcp_data";
    DT_FUZZ_START(0, FUZZ_TIMES_CONNECT, corpusPath, 0)
    {
        int listenFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (listenFd < 0) {
            continue;
        }
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        if (bind(listenFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            listen(listenFd, 8) != 0) {
            close(listenFd);
            continue;
        }
        int clientFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (clientFd < 0) {
            close(listenFd);
            continue;
        }
        struct sockaddr_in clientAddr;
        FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
        (void)bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr));
        (void)connect(clientFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

        int acceptFd = -1;
        for (int i = 0; i < 200; i++) {
            acceptFd = accept(listenFd, NULL, NULL);
            if (acceptFd >= 0) {
                break;
            }
            (void)usleep(1000);
        }
        if (acceptFd < 0) {
            close(clientFd);
            close(listenFd);
            continue;
        }
        (void)fcntl(acceptFd, F_SETFL, O_NONBLOCK);

        char buf[2048] = {0};
        size_t n = (size_t)FuzzInt(2, 64, 0, (int)sizeof(buf), "n");
        (void)send(clientFd, buf, n, MSG_DONTWAIT);
        (void)recv(acceptFd, buf, sizeof(buf), MSG_DONTWAIT);
        (void)send(acceptFd, buf, n, MSG_DONTWAIT);
        (void)recv(clientFd, buf, sizeof(buf), MSG_DONTWAIT);

        /* sendmsg/recvmsg 走 TcpSendmsg/TcpRecvmsg 分支 */
        struct iovec iov[2];
        iov[0].iov_base = buf;
        iov[0].iov_len = n / 2;
        iov[1].iov_base = buf + n / 2;
        iov[1].iov_len = n - n / 2;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = iov;
        msg.msg_iovlen = 2;
        (void)sendmsg(clientFd, &msg, MSG_DONTWAIT);
        struct iovec riov[2];
        riov[0].iov_base = buf;
        riov[0].iov_len = sizeof(buf) / 2;
        riov[1].iov_base = buf + sizeof(buf) / 2;
        riov[1].iov_len = sizeof(buf) / 2;
        struct msghdr rmsg;
        (void)memset(&rmsg, 0, sizeof(rmsg));
        rmsg.msg_iov = riov;
        rmsg.msg_iovlen = 2;
        (void)recvmsg(acceptFd, &rmsg, MSG_DONTWAIT);

        struct sockaddr_storage addrStorage;
        socklen_t addrLen = sizeof(addrStorage);
        (void)getsockname(clientFd, (struct sockaddr *)&addrStorage, &addrLen);
        addrLen = sizeof(addrStorage);
        (void)getpeername(clientFd, (struct sockaddr *)&addrStorage, &addrLen);

        int how = FuzzInt(3, SHUT_RDWR, 0, 3, "how");
        (void)shutdown(clientFd, how);
        close(acceptFd);
        close(clientFd);
        close(listenFd);
    }
    DT_FUZZ_END()
}

/* UDP 已绑定后的 sendmsg/recvmsg/地址查询组合路径 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_TCP_LOOPBACK_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_tcp_loopback";
    DT_FUZZ_START(0, FUZZ_TIMES_CONNECT, corpusPath, 0)
    {
        int listenFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (listenFd < 0) {
            continue;
        }
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        if (bind(listenFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            listen(listenFd, 8) != 0) {
            close(listenFd);
            continue;
        }

        int clientFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (clientFd >= 0) {
            struct sockaddr_in clientAddr;
            FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
            (void)bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr));
            (void)connect(clientFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

            int acceptFd = -1;
            for (int i = 0; i < 200; i++) {
                acceptFd = accept(listenFd, NULL, NULL);
                if (acceptFd >= 0) {
                    break;
                }
                (void)usleep(1000);
            }
            char buf[64] = {0};
            (void)memset(buf, 'A', sizeof(buf));
            size_t n = (size_t)FuzzInt(2, 16, 0, (int)sizeof(buf), "n");
            (void)send(clientFd, buf, n, MSG_DONTWAIT);
            if (acceptFd >= 0) {
                (void)recv(acceptFd, buf, sizeof(buf), MSG_DONTWAIT);
                close(acceptFd);
            }
            close(clientFd);
        }
        close(listenFd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_TCP_MSG_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_tcp_msg";
    DT_FUZZ_START(0, FUZZ_TIMES_CONNECT, corpusPath, 0)
    {
        int listenFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (listenFd < 0) {
            continue;
        }
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        if (bind(listenFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            listen(listenFd, 8) != 0) {
            close(listenFd);
            continue;
        }
        int clientFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (clientFd < 0) {
            close(listenFd);
            continue;
        }
        struct sockaddr_in clientAddr;
        FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
        (void)bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr));
        (void)connect(clientFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

        int acceptFd = -1;
        for (int i = 0; i < 200; i++) {
            acceptFd = accept(listenFd, NULL, NULL);
            if (acceptFd >= 0) {
                break;
            }
            (void)usleep(1000);
        }
        if (acceptFd < 0) {
            close(clientFd);
            close(listenFd);
            continue;
        }
        (void)fcntl(acceptFd, F_SETFL, O_NONBLOCK);

        char buf[512] = {0};
        (void)memset(buf, 'M', sizeof(buf));
        size_t n = (size_t)FuzzInt(2, 32, 0, (int)sizeof(buf), "n");
        struct iovec iov[2];
        iov[0].iov_base = buf;
        iov[0].iov_len = n / 2;
        iov[1].iov_base = buf + n / 2;
        iov[1].iov_len = n - n / 2;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = iov;
        msg.msg_iovlen = (size_t)FuzzInt(3, 2, 0, 2, "iovlen");
        (void)sendmsg(clientFd, &msg, MSG_DONTWAIT);

        struct msghdr rmsg;
        (void)memset(&rmsg, 0, sizeof(rmsg));
        rmsg.msg_iov = iov;
        rmsg.msg_iovlen = (size_t)FuzzInt(4, 2, 0, 2, "riovlen");
        (void)recvmsg(acceptFd, &rmsg, MSG_DONTWAIT);
        (void)sendmsg(acceptFd, &msg, MSG_DONTWAIT);
        (void)recvmsg(clientFd, &rmsg, MSG_DONTWAIT);

        close(acceptFd);
        close(clientFd);
        close(listenFd);
    }
    DT_FUZZ_END()
}

/* ---------------- UDP 已连接：send/recv/sendmsg/recvmsg ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_UDP_ADV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_udp_adv";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        (void)fcntl(fd, F_SETFL, O_NONBLOCK);
        struct sockaddr_in dest;
        FillAddr(&dest, AF_INET, FuzzPort(0), false);
        char buf[128] = {0};
        /* 未 bind 直接 sendto，走自动绑定路径 */
        (void)sendto(fd, buf, sizeof(buf), MSG_DONTWAIT, (const struct sockaddr *)&dest, sizeof(dest));
        (void)connect(fd, (const struct sockaddr *)&dest, sizeof(dest));
        (void)send(fd, buf, sizeof(buf), MSG_DONTWAIT);
        (void)recv(fd, buf, sizeof(buf), MSG_DONTWAIT);

        struct timeval tv;
        tv.tv_sec = (time_t)FuzzInt(1, 0, 0, 2, "tvSec");
        tv.tv_usec = (suseconds_t)FuzzInt(2, 0, 0, 999999, "tvUsec");
        (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        socklen_t tvLen = sizeof(tv);
        (void)getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, &tvLen);

        struct iovec iov;
        iov.iov_base = buf;
        iov.iov_len = sizeof(buf);
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        (void)recvmsg(fd, &msg, MSG_DONTWAIT);
        close(fd);
    }
    DT_FUZZ_END()
}

/* TCP 绑定冲突 / listen backlog / 空 accept / 未连接 shutdown 等分支 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_UDP_CONN_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_udp_conn";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int serverFd = MakeRealSocket(SOCK_DGRAM);
        int clientFd = MakeRealSocket(SOCK_DGRAM);
        if (serverFd < 0 || clientFd < 0) {
            if (serverFd >= 0) { close(serverFd); }
            if (clientFd >= 0) { close(clientFd); }
            continue;
        }
        (void)fcntl(serverFd, F_SETFL, O_NONBLOCK);
        (void)fcntl(clientFd, F_SETFL, O_NONBLOCK);
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        struct sockaddr_in clientAddr;
        FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
        if (bind(serverFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr)) != 0) {
            close(serverFd);
            close(clientFd);
            continue;
        }
        (void)connect(clientFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

        char buf[128] = {0};
        (void)memset(buf, 'U', sizeof(buf));
        size_t n = (size_t)FuzzInt(2, 16, 0, (int)sizeof(buf), "n");
        (void)send(clientFd, buf, n, MSG_DONTWAIT);
        (void)recv(serverFd, buf, sizeof(buf), MSG_DONTWAIT);
        (void)recv(clientFd, buf, sizeof(buf), MSG_DONTWAIT);

        struct iovec iov;
        iov.iov_base = buf;
        iov.iov_len = n;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        (void)sendmsg(clientFd, &msg, MSG_DONTWAIT);
        (void)recvmsg(serverFd, &msg, MSG_DONTWAIT);

        close(clientFd);
        close(serverFd);
    }
    DT_FUZZ_END()
}

/* ---------------- poll/select 就绪路径 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_UDP_DATA_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_udp_data";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int serverFd = MakeRealSocket(SOCK_DGRAM);
        int clientFd = MakeRealSocket(SOCK_DGRAM);
        if (serverFd < 0 || clientFd < 0) {
            if (serverFd >= 0) { close(serverFd); }
            if (clientFd >= 0) { close(clientFd); }
            continue;
        }
        (void)fcntl(serverFd, F_SETFL, O_NONBLOCK);
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        struct sockaddr_in clientAddr;
        FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
        if (bind(serverFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr)) != 0) {
            close(serverFd);
            close(clientFd);
            continue;
        }

        char buf[2048] = {0};
        (void)memset(buf, 'U', sizeof(buf));
        size_t n = (size_t)FuzzInt(2, 64, 0, (int)sizeof(buf), "n");
        struct iovec iov[2];
        iov[0].iov_base = buf;
        iov[0].iov_len = n / 2;
        iov[1].iov_base = buf;
        iov[1].iov_len = n - n / 2;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_name = &serverAddr;
        msg.msg_namelen = sizeof(serverAddr);
        msg.msg_iov = iov;
        msg.msg_iovlen = 2;
        (void)sendmsg(clientFd, &msg, MSG_DONTWAIT);

        struct sockaddr_storage srcStorage;
        socklen_t srcLen = sizeof(srcStorage);
        struct iovec riov[2];
        riov[0].iov_base = buf;
        riov[0].iov_len = sizeof(buf) / 2;
        riov[1].iov_base = buf;
        riov[1].iov_len = sizeof(buf) / 2;
        struct msghdr rmsg;
        (void)memset(&rmsg, 0, sizeof(rmsg));
        rmsg.msg_name = &srcStorage;
        rmsg.msg_namelen = srcLen;
        rmsg.msg_iov = riov;
        rmsg.msg_iovlen = 2;
        (void)recvmsg(serverFd, &rmsg, MSG_DONTWAIT);

        struct sockaddr_storage addrStorage;
        socklen_t addrLen = sizeof(addrStorage);
        (void)getsockname(serverFd, (struct sockaddr *)&addrStorage, &addrLen);
        addrLen = sizeof(addrStorage);
        (void)getpeername(serverFd, (struct sockaddr *)&addrStorage, &addrLen);
        close(clientFd);
        close(serverFd);
    }
    DT_FUZZ_END()
}

/* UDP 自动绑定 / connect / 超时选项 / recvmsg 组合路径 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_UDP_LOOPBACK_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_udp_loopback";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int serverFd = MakeRealSocket(SOCK_DGRAM);
        int clientFd = MakeRealSocket(SOCK_DGRAM);
        if (serverFd < 0 || clientFd < 0) {
            if (serverFd >= 0) { close(serverFd); }
            if (clientFd >= 0) { close(clientFd); }
            continue;
        }
        (void)fcntl(serverFd, F_SETFL, O_NONBLOCK);
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        struct sockaddr_in clientAddr;
        FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
        if (bind(serverFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr)) != 0) {
            close(serverFd);
            close(clientFd);
            continue;
        }

        char buf[128] = {0};
        (void)memset(buf, 'B', sizeof(buf));
        size_t n = (size_t)FuzzInt(2, 16, 0, (int)sizeof(buf), "n");
        for (int i = 0; i < 3; i++) {
            (void)sendto(clientFd, buf, n, MSG_DONTWAIT,
                (const struct sockaddr *)&serverAddr, sizeof(serverAddr));
            (void)recvfrom(serverFd, buf, sizeof(buf), MSG_DONTWAIT, NULL, NULL);
        }
        close(clientFd);
        close(serverFd);
    }
    DT_FUZZ_END()
}

/* 已建链后的收发/地址查询/shutdown 组合路径 */

