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

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SEND_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_send";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        bool nullBuf = FuzzBool(3, "nullBuf");
        size_t n = (size_t)FuzzInt(4, 16, 0, 70000, "n");
        int flags = FuzzInt(5, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        (void)send(fd, nullBuf ? NULL : buf, n, flags);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- write ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_RECV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_recv";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        bool nullBuf = FuzzBool(3, "nullBuf");
        size_t n = (size_t)FuzzInt(4, 16, 0, 70000, "n");
        int flags = FuzzInt(5, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        (void)recv(fd, nullBuf ? NULL : buf, n, flags);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- read ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_WRITE_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_write";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        bool nullBuf = FuzzBool(3, "nullBuf");
        size_t n = (size_t)FuzzInt(4, 16, 0, 70000, "n");
        (void)write(fd, nullBuf ? NULL : buf, n);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- recvfrom ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_READ_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_read";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        bool nullBuf = FuzzBool(3, "nullBuf");
        size_t n = (size_t)FuzzInt(4, 16, 0, 70000, "n");
        (void)read(fd, nullBuf ? NULL : buf, n);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- dup / dup2 / dup3 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SENDTO_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_sendto";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        char buf[128] = {0};
        bool nullBuf = FuzzBool(0, "nullBuf");
        size_t n = (size_t)FuzzInt(1, 16, 0, 70000, "n");
        int flags = FuzzInt(2, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, FuzzInt(3, AF_INET, 0, 64, "family"), FuzzPort(4), FuzzBool(5, "any"));
        bool nullAddr = FuzzBool(6, "nullAddr");
        socklen_t len = (socklen_t)FuzzInt(7, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "len");
        (void)sendto(fd, nullBuf ? NULL : buf, n, flags, nullAddr ? NULL : (const struct sockaddr *)addr, len);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- send ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_RECVFROM_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_recvfrom";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        (void)fcntl(fd, F_SETFL, O_NONBLOCK);
        char buf[128] = {0};
        bool nullBuf = FuzzBool(0, "nullBuf");
        size_t n = (size_t)FuzzInt(1, 16, 0, 70000, "n");
        int flags = FuzzInt(2, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, AF_INET, 0, true);
        bool nullAddr = FuzzBool(3, "nullAddr");
        bool nullLen = FuzzBool(4, "nullLen");
        socklen_t len = (socklen_t)FuzzInt(5, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "len");
        (void)recvfrom(fd, nullBuf ? NULL : buf, n, flags,
            nullAddr ? NULL : (struct sockaddr *)addr, nullLen ? NULL : &len);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- recv ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SENDMSG_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_sendmsg";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        char buf[128] = {0};
        struct iovec iov[8];
        for (int i = 0; i < 8; i++) {
            iov[i].iov_base = buf;
            iov[i].iov_len = (size_t)FuzzInt(0, 16, 0, 1024, "iovLen");
        }
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = iov;
        msg.msg_iovlen = (size_t)FuzzInt(1, 1, 0, 8, "iovlen");
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, FuzzInt(2, AF_INET, 0, 64, "family"), FuzzPort(3), false);
        msg.msg_name = FuzzBool(4, "nullName") ? NULL : addr;
        msg.msg_namelen = (socklen_t)FuzzInt(5, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "namelen");
        int flags = FuzzInt(6, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        bool nullMsg = FuzzBool(7, "nullMsg");
        (void)sendmsg(fd, nullMsg ? NULL : &msg, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_RECVMSG_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_recvmsg";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        (void)fcntl(fd, F_SETFL, O_NONBLOCK);
        char buf[128] = {0};
        struct iovec iov[8];
        for (int i = 0; i < 8; i++) {
            iov[i].iov_base = buf;
            iov[i].iov_len = (size_t)FuzzInt(0, 16, 0, 1024, "iovLen");
        }
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_iov = iov;
        msg.msg_iovlen = (size_t)FuzzInt(1, 1, 0, 8, "iovlen");
        struct sockaddr_storage addrStorage;
        struct sockaddr_in *addr = (struct sockaddr_in *)&addrStorage;
        FillAddr(addr, AF_INET, 0, true);
        msg.msg_name = FuzzBool(2, "nullName") ? NULL : addr;
        msg.msg_namelen = (socklen_t)FuzzInt(3, (int)sizeof(*addr), 0, (int)sizeof(addrStorage), "namelen");
        int flags = FuzzInt(4, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        bool nullMsg = FuzzBool(5, "nullMsg");
        (void)recvmsg(fd, nullMsg ? NULL : &msg, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- sendmmsg / recvmmsg ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SENDMMSG_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_sendmmsg";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        char buf[4][128];
        (void)memset(buf, 0, sizeof(buf));
        struct iovec iov[4];
        struct mmsghdr mmsg[4];
        (void)memset(mmsg, 0, sizeof(mmsg));
        for (int i = 0; i < 4; i++) {
            iov[i].iov_base = buf[i];
            iov[i].iov_len = (size_t)FuzzInt(0, 16, 0, 1024, "iovLen");
            mmsg[i].msg_hdr.msg_iov = &iov[i];
            mmsg[i].msg_hdr.msg_iovlen = 1;
        }
        unsigned int vlen = (unsigned int)FuzzInt(1, 1, 0, 4, "vlen");
        int flags = FuzzInt(2, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        bool nullVec = FuzzBool(3, "nullVec");
        (void)sendmmsg(fd, nullVec ? NULL : mmsg, vlen, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_RECVMMSG_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_recvmmsg";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM | SOCK_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        (void)fcntl(fd, F_SETFL, O_NONBLOCK);
        char buf[4][128];
        (void)memset(buf, 0, sizeof(buf));
        struct iovec iov[4];
        struct mmsghdr mmsg[4];
        (void)memset(mmsg, 0, sizeof(mmsg));
        for (int i = 0; i < 4; i++) {
            iov[i].iov_base = buf[i];
            iov[i].iov_len = (size_t)FuzzInt(0, 16, 0, 1024, "iovLen");
            mmsg[i].msg_hdr.msg_iov = &iov[i];
            mmsg[i].msg_hdr.msg_iovlen = 1;
        }
        unsigned int vlen = (unsigned int)FuzzInt(1, 1, 0, 4, "vlen");
        int flags = FuzzInt(2, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        struct timespec ts = {0, 0};
        bool nullTimeout = FuzzBool(3, "nullTimeout");
        bool nullVec = FuzzBool(4, "nullVec");
        (void)recvmmsg(fd, nullVec ? NULL : mmsg, vlen, flags, nullTimeout ? NULL : &ts);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- 诊断模块：dump / statistics ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_WRITEV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_writev";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        struct iovec iov[8];
        for (int i = 0; i < 8; i++) {
            iov[i].iov_base = buf;
            iov[i].iov_len = (size_t)FuzzInt(3, 16, 0, 1024, "iovLen");
        }
        int iovcnt = FuzzInt(4, 1, -2, 12, "iovcnt");
        bool nullIov = FuzzBool(5, "nullIov");
        (void)writev(fd, nullIov ? NULL : iov, iovcnt);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_READV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_readv";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_TCP_CLIENT, "socketType");
        int status = FuzzInt(1, SOCKET_STATUS_CREATED, 0, SOCKET_STATUS_LISTENED, "status");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        FuzzSocket fs = MakeFuzzSocket(type, status, fd);
        if (fs.sock == NULL) {
            continue;
        }
        fs.sock->sflag = O_NONBLOCK;
        g_socketMgr.table[fd] = fs.sock;
        char buf[128] = {0};
        struct iovec iov[8];
        for (int i = 0; i < 8; i++) {
            iov[i].iov_base = buf;
            iov[i].iov_len = (size_t)FuzzInt(3, 16, 0, 1024, "iovLen");
        }
        int iovcnt = FuzzInt(4, 1, -2, 12, "iovcnt");
        bool nullIov = FuzzBool(5, "nullIov");
        (void)readv(fd, nullIov ? NULL : iov, iovcnt);
        FreeFuzzSocket(&fs, fd);
    }
    DT_FUZZ_END()
}

/* ---------------- fcntl / fcntl64 ---------------- */

