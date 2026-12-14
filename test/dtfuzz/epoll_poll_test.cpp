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

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_CREATE_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_create";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int size = FuzzInt(0, 1, -1, 4096, "size");
        int fd = epoll_create(size);
        if (fd >= 0) {
            close(fd);
        }
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_CREATE1_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_create1";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int flags = FuzzInt(0, 0, 0, 0xFFFF, "flags");
        int fd = epoll_create1(flags);
        if (fd >= 0) {
            close(fd);
        }
    }
    DT_FUZZ_END()
}

/* ---------------- epoll_ctl ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_CTL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_ctl";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        int fd = MakeRealSocket(SOCK_STREAM);
        if (epfd < 0 || fd < 0) {
            if (epfd >= 0) {
                close(epfd);
            }
            if (fd >= 0) {
                close(fd);
            }
            continue;
        }
        int op = FuzzInt(0, EPOLL_CTL_ADD, 0, 8, "op");
        struct epoll_event ev;
        (void)memset(&ev, 0, sizeof(ev));
        ev.events = (uint32_t)FuzzInt(1, EPOLLIN, 0, 0xFFFFFFFF, "events");
        ev.data.fd = fd;
        bool nullEvent = FuzzBool(2, "nullEvent");
        (void)epoll_ctl(epfd, op, fd, nullEvent ? NULL : &ev);
        close(fd);
        close(epfd);
    }
    DT_FUZZ_END()
}

/* ---------------- epoll_wait / epoll_pwait ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_WAIT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_wait";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        if (epfd < 0) {
            continue;
        }
        struct epoll_event events[4];
        bool nullEvents = FuzzBool(0, "nullEvents");
        int maxevents = FuzzInt(1, 4, -2, 8, "maxevents");
        int timeout = FuzzInt(2, 0, 0, 5, "timeout");
        (void)epoll_wait(epfd, nullEvents ? NULL : events, maxevents, timeout);
        close(epfd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_PWAIT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_pwait";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        if (epfd < 0) {
            continue;
        }
        struct epoll_event events[4];
        bool nullEvents = FuzzBool(0, "nullEvents");
        int maxevents = FuzzInt(1, 4, -2, 8, "maxevents");
        int timeout = FuzzInt(2, 0, 0, 5, "timeout");
        sigset_t mask;
        (void)sigemptyset(&mask);
        bool nullMask = FuzzBool(3, "nullMask");
        (void)epoll_pwait(epfd, nullEvents ? NULL : events, maxevents, timeout, nullMask ? NULL : &mask);
        close(epfd);
    }
    DT_FUZZ_END()
}

/* 真实 socket 挂到 epoll 上并触发事件，覆盖 epoll 就绪/修改/删除路径 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_EVENTS_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_events";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        int serverFd = MakeRealSocket(SOCK_DGRAM);
        int clientFd = MakeRealSocket(SOCK_DGRAM);
        if (epfd < 0 || serverFd < 0 || clientFd < 0) {
            if (epfd >= 0) { close(epfd); }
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
            close(clientFd);
            close(serverFd);
            close(epfd);
            continue;
        }

        struct epoll_event ev;
        (void)memset(&ev, 0, sizeof(ev));
        ev.events = (uint32_t)FuzzInt(2, EPOLLIN, 0, 0xFFFFFFFF, "events");
        ev.data.fd = serverFd;
        (void)epoll_ctl(epfd, EPOLL_CTL_ADD, serverFd, &ev);

        char buf[64] = {0};
        (void)sendto(clientFd, buf, sizeof(buf), MSG_DONTWAIT,
            (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

        struct epoll_event outEvents[4];
        int timeout = FuzzInt(3, 10, 0, 50, "timeout");
        (void)epoll_wait(epfd, outEvents, 4, timeout);

        /* 非 HLC 管理的系统 fd 走 EpollCtlSysFd 分支 */
        int pipeFd[2] = {-1, -1};
        if (pipe(pipeFd) == 0) {
            struct epoll_event pipeEv;
            (void)memset(&pipeEv, 0, sizeof(pipeEv));
            pipeEv.events = EPOLLIN;
            pipeEv.data.fd = pipeFd[0];
            (void)epoll_ctl(epfd, EPOLL_CTL_ADD, pipeFd[0], &pipeEv);
            (void)epoll_wait(epfd, outEvents, 4, 0);
            (void)epoll_ctl(epfd, EPOLL_CTL_DEL, pipeFd[0], &pipeEv);
            close(pipeFd[0]);
            close(pipeFd[1]);
        }

        ev.events = (uint32_t)FuzzInt(4, EPOLLOUT, 0, 0xFFFFFFFF, "modEvents");
        (void)epoll_ctl(epfd, EPOLL_CTL_MOD, serverFd, &ev);
        (void)epoll_ctl(epfd, EPOLL_CTL_DEL, serverFd, &ev);
        close(clientFd);
        close(serverFd);
        close(epfd);
    }
    DT_FUZZ_END()
}

/* TCP 监听/连接就绪事件，覆盖 epoll 就绪事件处理路径 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_LIST_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_list";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        EpList *list = EpollListInit();
        if (list == NULL) {
            continue;
        }
        int fd = FuzzInt(0, 3, 0, 1023, "fd");
        EpItem item;
        (void)memset(&item, 0, sizeof(item));
        item.fd = fd;
        item.event.events = (uint32_t)FuzzInt(1, EPOLLIN, 0, 0xFFFFFFFF, "events");
        item.event.data.u64 = (uint64_t)FuzzInt(2, 0, 0, 0x7FFFFFFF, "data");
        (void)EpollListInsert(list, item);
        (void)EpollListInsert(NULL, item);

        struct epoll_event out;
        (void)IsExistInEpollList(list, fd, FuzzBool(3, "nullEv") ? NULL : &out);
        EpollListModify(list, fd, (uint32_t)FuzzInt(4, EPOLLOUT, 0, 0xFFFFFFFF, "mod"));
        item.event.events = (uint32_t)FuzzInt(5, EPOLLOUT, 0, 0xFFFFFFFF, "ev2");
        (void)EpollListReplace(list, item);
        (void)EpollListRemove(list, fd);
        /* 已删除后再删一次，覆盖 ENOENT 分支 */
        (void)EpollListRemove(list, fd);
        EpollListDestroy(list);
        EpollListDestroy(NULL);
    }
    DT_FUZZ_END()
}

/* ---------------- epoll 系统 fd / 阻塞等待 / 失效节点 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_SYSFD_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_sysfd";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        int pfd[2];
        if (epfd < 0 || pipe(pfd) != 0) {
            if (epfd >= 0) { close(epfd); }
            continue;
        }
        struct epoll_event ev;
        (void)memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN;
        ev.data.fd = pfd[0];
        /* 非 HLC 管理的 fd 走 EpollCtlSysFd，并累加 sysFdCnt */
        (void)epoll_ctl(epfd, EPOLL_CTL_ADD, pfd[0], &ev);
        char c = 'e';
        (void)write(pfd[1], &c, 1);

        struct epoll_event out[4];
        int timeout = FuzzBool(0, "block") ? -1 : 0;
        (void)epoll_wait(epfd, out, 4, timeout);

        /* 在 waitList 注入一个不存在的 fd，覆盖 EpollHandleInvalidFd */
        Socket *epSock = g_socketMgr.table[epfd];
        if (epSock != NULL) {
            EpollSocket *epSocket = GET_EPOLL_SOCKET(epSock);
            EpItem bogus;
            (void)memset(&bogus, 0, sizeof(bogus));
            bogus.fd = FuzzInt(1, 900, 0, MAX_TEST_FD, "bogusFd");
            bogus.event.events = EPOLLIN;
            (void)EpollListInsert(epSocket->ep.waitList, bogus);
            (void)epoll_wait(epfd, out, 4, 0);
        }

        (void)epoll_ctl(epfd, EPOLL_CTL_DEL, pfd[0], &ev);
        close(pfd[0]);
        close(pfd[1]);
        close(epfd);
    }
    DT_FUZZ_END()
}

/* ---------------- UDP 工具：rdlist/trxTable 构造与地址解析 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_EPOLL_TCP_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_epoll_tcp";
    DT_FUZZ_START(0, FUZZ_TIMES_CONNECT, corpusPath, 0)
    {
        int epfd = epoll_create1(0);
        int listenFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (epfd < 0 || listenFd < 0) {
            if (epfd >= 0) { close(epfd); }
            if (listenFd >= 0) { close(listenFd); }
            continue;
        }
        struct sockaddr_in serverAddr;
        FillAddr(&serverAddr, AF_INET, FuzzPort(0), false);
        if (bind(listenFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr)) != 0 ||
            listen(listenFd, 8) != 0) {
            close(listenFd);
            close(epfd);
            continue;
        }
        struct epoll_event ev;
        (void)memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN;
        ev.data.fd = listenFd;
        (void)epoll_ctl(epfd, EPOLL_CTL_ADD, listenFd, &ev);

        int clientFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (clientFd >= 0) {
            struct sockaddr_in clientAddr;
            FillAddr(&clientAddr, AF_INET, FuzzPort(1), false);
            (void)bind(clientFd, (const struct sockaddr *)&clientAddr, sizeof(clientAddr));
            (void)connect(clientFd, (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

            struct epoll_event outEvents[4];
            (void)epoll_wait(epfd, outEvents, 4, 100);
            int acceptFd = accept(listenFd, NULL, NULL);
            if (acceptFd >= 0) {
                ev.events = EPOLLIN | EPOLLOUT;
                ev.data.fd = acceptFd;
                (void)epoll_ctl(epfd, EPOLL_CTL_ADD, acceptFd, &ev);
                char buf[64] = {0};
                (void)send(clientFd, buf, sizeof(buf), MSG_DONTWAIT);
                (void)epoll_wait(epfd, outEvents, 4, 100);
                (void)recv(acceptFd, buf, sizeof(buf), MSG_DONTWAIT);
                (void)epoll_ctl(epfd, EPOLL_CTL_DEL, acceptFd, &ev);
                close(acceptFd);
            }
            close(clientFd);
        }
        close(listenFd);
        close(epfd);
    }
    DT_FUZZ_END()
}

/* poll 就绪/阻塞路径：UDP 收发与 TCP 监听/连接 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SELECT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_select";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        fd_set rd;
        fd_set wr;
        fd_set ex;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        FD_ZERO(&ex);
        if (fd < FD_SETSIZE) {
            FD_SET(fd, &rd);
            if (FuzzBool(0, "wrBit")) {
                FD_SET(fd, &wr);
            }
            if (FuzzBool(1, "exBit")) {
                FD_SET(fd, &ex);
            }
        }
        int maxfd = FuzzInt(2, fd + 1, 0, FD_SETSIZE, "maxfd");
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = (suseconds_t)FuzzInt(3, 0, 0, 1000, "usec");
        bool nullTimeout = FuzzBool(4, "nullTimeout");
        struct timeval *ptv = nullTimeout ? NULL : &tv;
        if (nullTimeout) {
            tv.tv_sec = 0;
            tv.tv_usec = 0;
            ptv = &tv;
        }
        (void)select(maxfd, FuzzBool(5, "nullRd") ? NULL : &rd,
            FuzzBool(6, "nullWr") ? NULL : &wr, FuzzBool(7, "nullEx") ? NULL : &ex, ptv);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- poll 参数校验 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_POLL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_poll";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int serverFd = MakeRealSocket(SOCK_DGRAM);
        int clientFd = MakeRealSocket(SOCK_DGRAM);
        if (serverFd < 0 || clientFd < 0) {
            if (serverFd >= 0) { close(serverFd); }
            if (clientFd >= 0) { close(clientFd); }
            continue;
        }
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
        char buf[64] = {0};
        (void)sendto(clientFd, buf, sizeof(buf), MSG_DONTWAIT,
            (const struct sockaddr *)&serverAddr, sizeof(serverAddr));

        struct pollfd pfd[2];
        (void)memset(pfd, 0, sizeof(pfd));
        pfd[0].fd = serverFd;
        pfd[0].events = POLLIN;
        pfd[1].fd = clientFd;
        pfd[1].events = POLLOUT;
        /* 数据已就绪，短超时即可返回，避免 HLC 阻塞模式在异常状态下长时间等待 */
        (void)poll(pfd, 2, 50);
        (void)poll(pfd, 2, 0);
        (void)recvfrom(serverFd, buf, sizeof(buf), MSG_DONTWAIT, NULL, NULL);
        close(serverFd);
        close(clientFd);

        int listenFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (listenFd < 0) {
            continue;
        }
        struct sockaddr_in listenAddr;
        FillAddr(&listenAddr, AF_INET, FuzzPort(2), false);
        if (bind(listenFd, (const struct sockaddr *)&listenAddr, sizeof(listenAddr)) != 0 ||
            listen(listenFd, 8) != 0) {
            close(listenFd);
            continue;
        }
        int tcpFd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (tcpFd >= 0) {
            (void)connect(tcpFd, (const struct sockaddr *)&listenAddr, sizeof(listenAddr));
            struct pollfd tpfd[2];
            (void)memset(tpfd, 0, sizeof(tpfd));
            tpfd[0].fd = listenFd;
            tpfd[0].events = POLLIN;
            tpfd[1].fd = tcpFd;
            tpfd[1].events = POLLOUT;
            (void)poll(tpfd, 2, 50);
            int acceptFd = accept(listenFd, NULL, NULL);
            if (acceptFd >= 0) {
                close(acceptFd);
            }
            close(tcpFd);
        }
        close(listenFd);
    }
    DT_FUZZ_END()
}

/* ---------------- select ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_POLL_NULL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_poll_null";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        struct pollfd fds[4];
        (void)memset(fds, 0, sizeof(fds));
        fds[0].fd = fd;
        fds[0].events = (short)FuzzInt(0, POLLIN, 0, 0xFFFF, "events");
        fds[1].fd = FuzzInt(1, -1, -1, MAX_TEST_FD, "fd1");
        fds[1].events = (short)FuzzInt(2, POLLIN, 0, 0xFFFF, "events1");
        nfds_t nfds = (nfds_t)FuzzInt(3, 2, 0, 4, "nfds");
        int timeout = FuzzInt(4, 0, 0, 5, "timeout");
        bool nullFds = FuzzBool(5, "nullFds");
        (void)poll(nullFds ? NULL : fds, nfds, timeout);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- ppoll ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_POLL_READY_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_poll_ready";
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

        char buf[64] = {0};
        (void)memset(buf, 'P', sizeof(buf));
        (void)send(clientFd, buf, sizeof(buf), MSG_DONTWAIT);

        struct pollfd pfd[2];
        (void)memset(pfd, 0, sizeof(pfd));
        pfd[0].fd = acceptFd;
        pfd[0].events = (short)FuzzInt(2, POLLIN | POLLOUT, 0, 0xFFFF, "events");
        pfd[1].fd = clientFd;
        pfd[1].events = (short)FuzzInt(3, POLLIN, 0, 0xFFFF, "events2");
        (void)poll(pfd, 2, 0);

        struct timespec ts = {0, 0};
        (void)ppoll(pfd, 2, &ts, NULL);

        fd_set rd;
        fd_set wr;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        FD_SET(acceptFd, &rd);
        FD_SET(acceptFd, &wr);
        struct timeval tv = {0, 0};
        (void)select(acceptFd + 1, &rd, &wr, NULL, &tv);
        /* timeout 为 NULL 走阻塞模式；acceptFd 可写，立即返回 */
        (void)select(acceptFd + 1, NULL, &wr, NULL, NULL);

        (void)recv(acceptFd, buf, sizeof(buf), MSG_DONTWAIT);
        close(acceptFd);
        close(clientFd);
        close(listenFd);
    }
    DT_FUZZ_END()
}

/* ---------------- 统计模块：文件落盘/连接时延 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_PPOLL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_ppoll";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        struct pollfd fds[4];
        (void)memset(fds, 0, sizeof(fds));
        fds[0].fd = fd;
        fds[0].events = (short)FuzzInt(0, POLLIN, 0, 0xFFFF, "events");
        nfds_t nfds = (nfds_t)FuzzInt(1, 1, 0, 4, "nfds");
        struct timespec ts;
        ts.tv_sec = FuzzInt(2, 0, 0, 1, "tv_sec");
        ts.tv_nsec = (long)FuzzInt(3, 0, -100, 1000000, "tv_nsec");
        sigset_t mask;
        (void)sigemptyset(&mask);
        bool nullMask = FuzzBool(5, "nullMask");
        (void)ppoll(fds, nfds, &ts, nullMask ? NULL : &mask);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- setsockopt ---------------- */

