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

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_CREATE_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_create";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int domain = FuzzInt(0, AF_INET, 0, 64, "domain");
        int type = FuzzInt(1, SOCK_STREAM, 0, 0xFFFF, "type");
        int protocol = FuzzInt(2, 0, 0, 512, "protocol");
        int fd = socket(domain, type, protocol);
        if (fd >= 0) {
            close(fd);
        }
    }
    DT_FUZZ_END()
}

/* ---------------- bind ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_BIND_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_bind";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, FuzzInt(0, AF_INET, 0, 64, "family"), FuzzPort(1), FuzzBool(2, "any"));
        bool nullAddr = FuzzBool(3, "nullAddr");
        socklen_t len = (socklen_t)FuzzInt(4, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "len");
        (void)bind(fd, nullAddr ? NULL : (const struct sockaddr *)addr, len);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- connect ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_LISTEN_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_listen";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_in addr;
        FillAddr(&addr, AF_INET, FuzzPort(0), false);
        (void)bind(fd, (const struct sockaddr *)&addr, sizeof(addr));
        int backlog = FuzzInt(1, 1, -1, 4096, "backlog");
        (void)listen(fd, backlog);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- accept ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_CONNECT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_connect";
    DT_FUZZ_START(0, FUZZ_TIMES_CONNECT, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, FuzzInt(0, AF_INET, 0, 64, "family"), FuzzPort(1), FuzzBool(2, "any"));
        bool nullAddr = FuzzBool(3, "nullAddr");
        socklen_t len = (socklen_t)FuzzInt(4, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "len");
        (void)connect(fd, nullAddr ? NULL : (const struct sockaddr *)addr, len);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- listen ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_ACCEPT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_accept";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM | SOCK_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_in addr;
        FillAddr(&addr, AF_INET, FuzzPort(0), false);
        (void)bind(fd, (const struct sockaddr *)&addr, sizeof(addr));
        (void)listen(fd, 1);
        struct sockaddr_storage peerStorage;
        struct sockaddr_in *peer = (struct sockaddr_in *)&peerStorage;
        FillAddr(peer, AF_INET, 0, true);
        bool nullAddr = FuzzBool(1, "nullAddr");
        bool nullLen = FuzzBool(2, "nullLen");
        socklen_t len = (socklen_t)FuzzInt(3, (int)sizeof(*peer), 0, (int)sizeof(peerStorage), "len");
        (void)accept(fd, nullAddr ? NULL : (struct sockaddr *)peer, nullLen ? NULL : &len);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- sendto ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_CLOSE_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_close";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd >= 0) {
            close(fd);
        }
        int invalidFd = FuzzInt(0, MAX_TEST_FD, 900, MAX_TEST_FD, "invalidFd");
        (void)close(invalidFd);
    }
    DT_FUZZ_END()
}

/* ---------------- epoll_create / epoll_create1 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_DUP_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_dup";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        int newfd = dup(fd);
        if (newfd >= 0) {
            close(newfd);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_DUP2_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_dup2";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        int newfd = 200 + FuzzInt(0, 0, 0, 99, "newfd");
        int ret = dup2(fd, newfd);
        if (ret >= 0 && ret != fd) {
            close(ret);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_DUP3_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_dup3";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        int newfd = 300 + FuzzInt(0, 0, 0, 99, "newfd");
        int flags = FuzzInt(1, 0, 0, 0xFFFF, "flags");
        int ret = dup3(fd, newfd, flags);
        if (ret >= 0 && ret != fd) {
            close(ret);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- close ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SHUTDOWN_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_shutdown";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        g_socketMgr.table[fd] = fs.sock;
        int how = FuzzInt(3, SHUT_RD, -2, 8, "how");
        (void)shutdown(fd, how);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- writev / readv ---------------- */

