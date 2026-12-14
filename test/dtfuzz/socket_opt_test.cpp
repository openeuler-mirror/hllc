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

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_SETSOCKOPT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_setsockopt";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCK_STREAM, SOCK_STREAM, SOCK_DGRAM, "type");
        int fd = MakeRealSocket(type);
        if (fd < 0) {
            continue;
        }
        int level = FuzzInt(1, SOL_SOCKET, 0, 300, "level");
        int optname = FuzzInt(2, SO_REUSEADDR, 0, 200, "optname");
        char optbuf[128];
        (void)memset(optbuf, 0, sizeof(optbuf));
        struct timeval tv = {0, 0};
        (void)memcpy(optbuf, &tv, sizeof(tv));
        socklen_t optlen = (socklen_t)FuzzInt(3, (int)sizeof(int), 0, (int)sizeof(optbuf), "optlen");
        bool nullVal = FuzzBool(4, "nullVal");
        (void)setsockopt(fd, level, optname, nullVal ? NULL : optbuf, optlen);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- getsockopt ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_GETSOCKOPT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_getsockopt";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int type = FuzzInt(0, SOCK_STREAM, SOCK_STREAM, SOCK_DGRAM, "type");
        int fd = MakeRealSocket(type);
        if (fd < 0) {
            continue;
        }
        int level = FuzzInt(1, SOL_SOCKET, 0, 300, "level");
        int optname = FuzzInt(2, SO_RCVTIMEO, 0, 200, "optname");
        char optbuf[128];
        (void)memset(optbuf, 0, sizeof(optbuf));
        socklen_t optlen = (socklen_t)FuzzInt(3, (int)sizeof(optbuf), 0, (int)sizeof(optbuf), "optlen");
        bool nullVal = FuzzBool(4, "nullVal");
        bool nullLen = FuzzBool(5, "nullLen");
        (void)getsockopt(fd, level, optname, nullVal ? NULL : optbuf, nullLen ? NULL : &optlen);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- multicast ----------------
 * 配置中组播地址范围为 225.0.0.1 ~ 225.0.0.100，端口范围 50000 ~ 51023。
 * 这里覆盖 setsockopt 加入/退出组播域、组播 sendto/sendmsg/recvfrom 的参数级路径。 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_FCNTL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_fcntl";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        static const int cmds[] = {
            F_GETFL, F_SETFL, F_GETFD, F_SETFD, F_DUPFD, F_DUPFD_CLOEXEC,
            F_GETOWN, F_SETOWN, 0x7FFFFFFF
        };
        int cmd = cmds[FuzzInt(0, 0, 0, (int)(sizeof(cmds) / sizeof(cmds[0])) - 1, "cmdIdx")];
        unsigned long arg = (unsigned long)FuzzInt(1, 0, 0, 0xFFFF, "arg");
        int ret = fcntl(fd, cmd, arg);
        if (ret >= 0 && (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC)) {
            close(ret);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_FCNTL64_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_fcntl64";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        static const int cmds[] = {
            F_GETFL, F_SETFL, F_GETFD, F_SETFD, F_DUPFD, F_DUPFD_CLOEXEC,
            F_GETOWN, F_SETOWN, 0x7FFFFFFF
        };
        int cmd = cmds[FuzzInt(0, 0, 0, (int)(sizeof(cmds) / sizeof(cmds[0])) - 1, "cmdIdx")];
        unsigned long arg = (unsigned long)FuzzInt(1, 0, 0, 0xFFFF, "arg");
        int ret = fcntl64(fd, cmd, arg);
        if (ret >= 0 && (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC)) {
            close(ret);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- getsockname / getpeername ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_IOCTL_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_ioctl";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_STREAM);
        if (fd < 0) {
            continue;
        }
        static const unsigned long ops[] = {
            FIONBIO, FIONREAD, FIOASYNC, SIOCGIFCONF, 0xDEADBEEFUL
        };
        unsigned long op = ops[FuzzInt(0, 0, 0, (int)(sizeof(ops) / sizeof(ops[0])) - 1, "opIdx")];
        int value = FuzzInt(1, 0, -1, 1, "value");
        bool nullArg = FuzzBool(2, "nullArg");
        (void)ioctl(fd, op, nullArg ? NULL : &value);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- sendmsg / recvmsg ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_GETSOCKNAME_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_getsockname";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int status = FuzzInt(0, SOCKET_STATUS_BIND, 0, SOCKET_STATUS_CLOSED, "status");
        int fd = FuzzInt(1, 15, 3, MAX_TEST_FD, "fd");
        Socket s;
        (void)memset(&s, 0, sizeof(s));
        s.fd = fd;
        s.status = (SOCKET_STATUS)status;
        s.type = SOCKET_TYPE_TCP_CLIENT;
        struct sockaddr_in local;
        FillAddr(&local, AF_INET, FuzzPort(2), false);
        (void)memcpy(&s.localAddr, &local, sizeof(local));
        g_socketMgr.table[fd] = &s;
        struct sockaddr_storage out;
        bool nullAddr = FuzzBool(3, "nullAddr");
        bool nullLen = FuzzBool(4, "nullLen");
        socklen_t len = (socklen_t)FuzzInt(5, (int)sizeof(struct sockaddr_in), 0, (int)sizeof(out), "len");
        (void)getsockname(fd, nullAddr ? NULL : (struct sockaddr *)&out, nullLen ? NULL : &len);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_GETPEERNAME_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_getpeername";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int status = FuzzInt(0, SOCKET_STATUS_CONNECTED, 0, SOCKET_STATUS_CLOSED, "status");
        int type = FuzzInt(1, SOCKET_TYPE_TCP_CLIENT, SOCKET_TYPE_EPOLL, SOCKET_TYPE_UDP, "socketType");
        int fd = FuzzInt(2, 15, 3, MAX_TEST_FD, "fd");
        Socket s;
        (void)memset(&s, 0, sizeof(s));
        s.fd = fd;
        s.status = (SOCKET_STATUS)status;
        s.type = (SOCKET_TYPE)type;
        struct sockaddr_in remote;
        FillAddr(&remote, AF_INET, FuzzPort(3), false);
        (void)memcpy(&s.remoteAddr, &remote, sizeof(remote));
        g_socketMgr.table[fd] = &s;
        struct sockaddr_storage out;
        bool nullAddr = FuzzBool(4, "nullAddr");
        bool nullLen = FuzzBool(5, "nullLen");
        socklen_t len = (socklen_t)FuzzInt(6, (int)sizeof(struct sockaddr_in), 0, (int)sizeof(out), "len");
        (void)getpeername(fd, nullAddr ? NULL : (struct sockaddr *)&out, nullLen ? NULL : &len);
        g_socketMgr.table[fd] = NULL;
    }
    DT_FUZZ_END()
}

/* ---------------- ioctl ---------------- */

