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

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_MCAST_JOIN_LEAVE_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_mcast_join_leave";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_storage localStorage;
        struct sockaddr_in *local = (struct sockaddr_in *)&localStorage;
        FillAddr(local, AF_INET, FuzzPort(0), true);
        (void)bind(fd, (const struct sockaddr *)local, sizeof(*local));

        struct ip_mreq mreq;
        (void)memset(&mreq, 0, sizeof(mreq));
        /* 0xE1000000 即 225.0.0.0，索引越过配置范围时走拒绝分支 */
        mreq.imr_multiaddr.s_addr = htonl(0xE1000000u + (uint32_t)FuzzInt(1, 1, 0, 130, "mcastIdx"));
        mreq.imr_interface.s_addr = FuzzBool(2, "ifAny") ? htonl(INADDR_ANY) : htonl(INADDR_LOOPBACK);
        bool nullMreq = FuzzBool(3, "nullMreq");
        socklen_t mreqLen = (socklen_t)FuzzInt(4, (int)sizeof(mreq), 0, (int)sizeof(mreq), "mreqLen");
        (void)setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, nullMreq ? NULL : &mreq, mreqLen);

        int loop = FuzzInt(5, 1, -1, 2, "loop");
        socklen_t loopLen = (socklen_t)FuzzInt(6, (int)sizeof(loop), 0, (int)sizeof(loop), "loopLen");
        (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, loopLen);

        (void)setsockopt(fd, IPPROTO_IP, IP_DROP_MEMBERSHIP, nullMreq ? NULL : &mreq, mreqLen);
        close(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_MCAST_RECV_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_mcast_recv";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        (void)fcntl(fd, F_SETFL, O_NONBLOCK);
        struct sockaddr_storage localStorage;
        struct sockaddr_in *local = (struct sockaddr_in *)&localStorage;
        FillAddr(local, AF_INET, FuzzPort(0), true);
        (void)bind(fd, (const struct sockaddr *)local, sizeof(*local));

        struct ip_mreq mreq;
        (void)memset(&mreq, 0, sizeof(mreq));
        mreq.imr_multiaddr.s_addr = htonl(0xE1000000u + (uint32_t)FuzzInt(1, 1, 1, 100, "joinIdx"));
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        (void)setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));

        char buf[128] = {0};
        size_t n = (size_t)FuzzInt(2, 16, 0, (int)sizeof(buf), "n");
        int flags = FuzzInt(3, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        struct sockaddr_storage srcStorage;
        struct sockaddr_in *src = (struct sockaddr_in *)&srcStorage;
        FillAddr(src, AF_INET, 0, true);
        socklen_t len = (socklen_t)FuzzInt(4, (int)sizeof(*src), 0, (int)sizeof(srcStorage), "len");
        (void)recvfrom(fd, buf, n, flags, (struct sockaddr *)src, &len);

        struct iovec iov[2];
        iov[0].iov_base = buf;
        iov[0].iov_len = 8;
        iov[1].iov_base = buf;
        iov[1].iov_len = 8;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_name = src;
        msg.msg_namelen = len;
        msg.msg_iov = iov;
        msg.msg_iovlen = (size_t)FuzzInt(5, 1, 0, 2, "iovlen");
        (void)recvmsg(fd, &msg, flags);
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- loopback data plane ----------------
 * 同进程内建立 TCP/UDP 收发闭环，覆盖 tcp_mgr/udp_mgr 与 ubr 数据面的正常路径。 */

TEST_F(DtfuzzAllInterceptTest, ALL_SOCKET_MCAST_SEND_DTFUZZ) {
    char corpusPath[] = "./corpus/all_socket_mcast_send";
    /* 无 UB 设备时组播发送会走 UbrTrxConnect 等对端 accept，默认 connect_timeout=10s；
     * 临时收紧到 1s，避免个别随机输入把用例拖到分钟级。 */
    uint32_t oldConnectTimeout = g_hlcConfig->connectTimeout;
    g_hlcConfig->connectTimeout = 1;
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = MakeRealSocket(SOCK_DGRAM);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_storage localStorage;
        struct sockaddr_in *local = (struct sockaddr_in *)&localStorage;
        FillAddr(local, AF_INET, FuzzPort(0), true);
        (void)bind(fd, (const struct sockaddr *)local, sizeof(*local));

        struct ip_mreq mreq;
        (void)memset(&mreq, 0, sizeof(mreq));
        mreq.imr_multiaddr.s_addr = htonl(0xE1000000u + (uint32_t)FuzzInt(1, 1, 1, 100, "joinIdx"));
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
        (void)setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq));

        struct sockaddr_storage destStorage;
        struct sockaddr_in *dest = (struct sockaddr_in *)&destStorage;
        FillMcastAddr(dest, FuzzInt(2, 1, 0, 130, "destIdx"), FuzzPort(3));
        char buf[1024] = {0};
        size_t n = (size_t)FuzzInt(4, 16, 0, (int)sizeof(buf), "n");
        int flags = FuzzInt(5, MSG_DONTWAIT, 0, 0xFFFF, "flags");
        socklen_t len = (socklen_t)FuzzInt(6, (int)sizeof(*dest), 0, (int)sizeof(destStorage), "len");
        (void)sendto(fd, buf, n, flags, (const struct sockaddr *)dest, len);

        struct iovec iov[2];
        iov[0].iov_base = buf;
        iov[0].iov_len = 8;
        iov[1].iov_base = buf;
        iov[1].iov_len = 8;
        struct msghdr msg;
        (void)memset(&msg, 0, sizeof(msg));
        msg.msg_name = dest;
        msg.msg_namelen = len;
        msg.msg_iov = iov;
        msg.msg_iovlen = (size_t)FuzzInt(7, 1, 0, 2, "iovlen");
        (void)sendmsg(fd, &msg, flags);
        close(fd);
    }
    DT_FUZZ_END()
    g_hlcConfig->connectTimeout = oldConnectTimeout;
}

