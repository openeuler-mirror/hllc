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
/*
* Description: hlc_varg fcntl/ioctl 第三参数分类与取值表 UT 用例
 */


#include <stdarg.h>
#include <stdint.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/sockios.h>
#include "gtest/gtest.h"
/* hlc_varg.h 未加 extern "C"，其实现为 C 链接；此处按 C 链接引入以匹配符号 */
extern "C" {
#include "hlc_varg.h"
}

/* 通过可变参数包装调用，验证 HlcTakeFcntlArg 对 va_list 的解析结果。
 * 待解析的第三参数必须以真正的可变参数形式传入，故包装函数使用 ... 。 */
static bool TakeFcntlInt(int cmd, unsigned long *arg, ...)
{
    va_list ap;
    va_start(ap, arg);
    bool ret = HlcTakeFcntlArg(cmd, ap, arg);
    va_end(ap);
    return ret;
}

static bool TakeFcntlPtr(int cmd, unsigned long *arg, ...)
{
    va_list ap;
    va_start(ap, arg);
    bool ret = HlcTakeFcntlArg(cmd, ap, arg);
    va_end(ap);
    return ret;
}

static bool TakeFcntlNone(int cmd, unsigned long *arg, ...)
{
    va_list ap;
    va_start(ap, arg);
    bool ret = HlcTakeFcntlArg(cmd, ap, arg);
    va_end(ap);
    return ret;
}

/* ****************************************************************************
测试用例描述:fcntl 无第三参数命令分类
预期结果:全部返回 HLC_ARG_NONE
**************************************************************************** */
TEST(HlcVargTest, FCNTL_KIND_NONE)
{
    EXPECT_EQ(HlcFcntlArgKind(F_GETFD), HLC_ARG_NONE);
    EXPECT_EQ(HlcFcntlArgKind(F_GETFL), HLC_ARG_NONE);
    EXPECT_EQ(HlcFcntlArgKind(F_GETOWN), HLC_ARG_NONE);
#ifdef F_GETSIG
    EXPECT_EQ(HlcFcntlArgKind(F_GETSIG), HLC_ARG_NONE);
#endif
#ifdef F_GETLEASE
    EXPECT_EQ(HlcFcntlArgKind(F_GETLEASE), HLC_ARG_NONE);
#endif
#ifdef F_GETPIPE_SZ
    EXPECT_EQ(HlcFcntlArgKind(F_GETPIPE_SZ), HLC_ARG_NONE);
#endif
#ifdef F_GET_SEALS
    EXPECT_EQ(HlcFcntlArgKind(F_GET_SEALS), HLC_ARG_NONE);
#endif
}

/* ****************************************************************************
测试用例描述:fcntl 第三参数为 int 的命令分类
预期结果:全部返回 HLC_ARG_INT
**************************************************************************** */
TEST(HlcVargTest, FCNTL_KIND_INT)
{
    EXPECT_EQ(HlcFcntlArgKind(F_DUPFD), HLC_ARG_INT);
    EXPECT_EQ(HlcFcntlArgKind(F_SETFD), HLC_ARG_INT);
    EXPECT_EQ(HlcFcntlArgKind(F_SETFL), HLC_ARG_INT);
    EXPECT_EQ(HlcFcntlArgKind(F_SETOWN), HLC_ARG_INT);
#ifdef F_DUPFD_CLOEXEC
    EXPECT_EQ(HlcFcntlArgKind(F_DUPFD_CLOEXEC), HLC_ARG_INT);
#endif
#ifdef F_DUPFD_QUERY
    EXPECT_EQ(HlcFcntlArgKind(F_DUPFD_QUERY), HLC_ARG_INT);
#endif
#ifdef F_SETSIG
    EXPECT_EQ(HlcFcntlArgKind(F_SETSIG), HLC_ARG_INT);
#endif
#ifdef F_SETLEASE
    EXPECT_EQ(HlcFcntlArgKind(F_SETLEASE), HLC_ARG_INT);
#endif
#ifdef F_NOTIFY
    EXPECT_EQ(HlcFcntlArgKind(F_NOTIFY), HLC_ARG_INT);
#endif
#ifdef F_SETPIPE_SZ
    EXPECT_EQ(HlcFcntlArgKind(F_SETPIPE_SZ), HLC_ARG_INT);
#endif
#ifdef F_ADD_SEALS
    EXPECT_EQ(HlcFcntlArgKind(F_ADD_SEALS), HLC_ARG_INT);
#endif
}

/* ****************************************************************************
测试用例描述:fcntl 第三参数为指针的命令分类
预期结果:全部返回 HLC_ARG_PTR
**************************************************************************** */
TEST(HlcVargTest, FCNTL_KIND_PTR)
{
    EXPECT_EQ(HlcFcntlArgKind(F_GETLK), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETLK), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETLKW), HLC_ARG_PTR);
#if defined(F_GETLK64) && defined(F_SETLK64) && defined(F_SETLKW64)
    EXPECT_EQ(HlcFcntlArgKind(F_GETLK64), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETLK64), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETLKW64), HLC_ARG_PTR);
#endif
#if defined(F_OFD_GETLK) && defined(F_OFD_SETLK) && defined(F_OFD_SETLKW)
    EXPECT_EQ(HlcFcntlArgKind(F_OFD_GETLK), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_OFD_SETLK), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_OFD_SETLKW), HLC_ARG_PTR);
#endif
#if defined(F_GETOWN_EX) && defined(F_SETOWN_EX)
    EXPECT_EQ(HlcFcntlArgKind(F_GETOWN_EX), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETOWN_EX), HLC_ARG_PTR);
#endif
#ifdef F_GETOWNER_UIDS
    EXPECT_EQ(HlcFcntlArgKind(F_GETOWNER_UIDS), HLC_ARG_PTR);
#endif
#if defined(F_GET_RW_HINT) && defined(F_SET_RW_HINT) && \
    defined(F_GET_FILE_RW_HINT) && defined(F_SET_FILE_RW_HINT)
    EXPECT_EQ(HlcFcntlArgKind(F_GET_RW_HINT), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SET_RW_HINT), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_GET_FILE_RW_HINT), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SET_FILE_RW_HINT), HLC_ARG_PTR);
#endif
#if defined(F_GETDELEG) && defined(F_SETDELEG)
    EXPECT_EQ(HlcFcntlArgKind(F_GETDELEG), HLC_ARG_PTR);
    EXPECT_EQ(HlcFcntlArgKind(F_SETDELEG), HLC_ARG_PTR);
#endif
}

/* ****************************************************************************
测试用例描述:fcntl 未识别命令
预期结果:返回 HLC_ARG_UNKNOWN，且 HlcTakeFcntlArg 不读取参数、返回 false、
         输出参数被清零
**************************************************************************** */
TEST(HlcVargTest, FCNTL_UNKNOWN_CMD)
{
    const int unknownCmd = 0x7FFFFFFF;
    EXPECT_EQ(HlcFcntlArgKind(unknownCmd), HLC_ARG_UNKNOWN);

    unsigned long arg = 0xDEADBEEFUL;
    EXPECT_FALSE(TakeFcntlInt(unknownCmd, &arg, 5));
    EXPECT_EQ(arg, 0UL);
}

/* ****************************************************************************
测试用例描述:fcntl 无参命令取参
预期结果:返回 true，arg 被置 0
**************************************************************************** */
TEST(HlcVargTest, FCNTL_TAKE_NONE)
{
    unsigned long arg = 0xDEADBEEFUL;
    EXPECT_TRUE(TakeFcntlNone(F_GETFD, &arg));
    EXPECT_EQ(arg, 0UL);

    arg = 0xDEADBEEFUL;
    EXPECT_TRUE(TakeFcntlNone(F_GETFL, &arg));
    EXPECT_EQ(arg, 0UL);
}

/* ****************************************************************************
测试用例描述:fcntl int 参数取参（正数与负数符号扩展）
预期结果:返回 true 且按 int 正确转换；负值经 long 进行符号扩展
**************************************************************************** */
TEST(HlcVargTest, FCNTL_TAKE_INT_SIGN_EXTEND)
{
    unsigned long arg = 0;
    EXPECT_TRUE(TakeFcntlInt(F_SETFD, &arg, 7));
    EXPECT_EQ(arg, 7UL);

    arg = 0;
    EXPECT_TRUE(TakeFcntlInt(F_SETOWN, &arg, -1));
    EXPECT_EQ(arg, (unsigned long)(long)-1);

    arg = 0;
    EXPECT_TRUE(TakeFcntlInt(F_SETOWN, &arg, -12345));
    EXPECT_EQ(arg, (unsigned long)(long)-12345);

    arg = 0;
    EXPECT_TRUE(TakeFcntlInt(F_SETFL, &arg, 0x1234));
    EXPECT_EQ(arg, 0x1234UL);
}

/* ****************************************************************************
测试用例描述:fcntl 指针参数取参
预期结果:返回 true，arg 为指针地址的无符号整数形式
**************************************************************************** */
TEST(HlcVargTest, FCNTL_TAKE_PTR)
{
    int dummy = 0;
    void *ptr = static_cast<void *>(&dummy);
    unsigned long arg = 0;
    EXPECT_TRUE(TakeFcntlPtr(F_GETLK, &arg, ptr));
    EXPECT_EQ(arg, static_cast<unsigned long>(reinterpret_cast<uintptr_t>(ptr)));

    arg = 0;
    EXPECT_TRUE(TakeFcntlPtr(F_SETLKW, &arg, nullptr));
    EXPECT_EQ(arg, 0UL);
}

/* ****************************************************************************
测试用例描述:传统 sockios 操作分类为指针参数
预期结果:全部返回 HLC_IOCTL_ARG_PTR
**************************************************************************** */
TEST(HlcVargTest, IOCTL_KIND_SOCKIO_PTR)
{
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFNAME), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFFLAGS), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFFLAGS), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFDSTADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFDSTADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFBRDADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFBRDADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFNETMASK), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFNETMASK), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFMTU), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFMTU), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFHWADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCSIFHWADDR), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCGIFINDEX), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCADDMULTI), HLC_IOCTL_ARG_PTR);
    EXPECT_EQ(HlcIoctlArgKind(SIOCDELMULTI), HLC_IOCTL_ARG_PTR);
#ifdef SIOCGPGRP
    EXPECT_EQ(HlcIoctlArgKind(SIOCGPGRP), HLC_IOCTL_ARG_PTR);
#endif
#ifdef SIOCATMARK
    EXPECT_EQ(HlcIoctlArgKind(SIOCATMARK), HLC_IOCTL_ARG_PTR);
#endif
#ifdef SIOCOUTQNSD
    EXPECT_EQ(HlcIoctlArgKind(SIOCOUTQNSD), HLC_IOCTL_ARG_PTR);
#endif
#ifdef SIOCGSTAMP
    EXPECT_EQ(HlcIoctlArgKind(SIOCGSTAMP), HLC_IOCTL_ARG_PTR);
#endif
#ifdef SIOCGSTAMPNS
    EXPECT_EQ(HlcIoctlArgKind(SIOCGSTAMPNS), HLC_IOCTL_ARG_PTR);
#endif
#ifdef SIOCETHTOOL
    EXPECT_EQ(HlcIoctlArgKind(SIOCETHTOOL), HLC_IOCTL_ARG_PTR);
#endif
}

/* ****************************************************************************
测试用例描述:ioctl 无第三参数操作分类
预期结果:全部返回 HLC_IOCTL_ARG_NONE
**************************************************************************** */
TEST(HlcVargTest, IOCTL_KIND_NONE)
{
#ifdef FIOCLEX
    EXPECT_EQ(HlcIoctlArgKind(FIOCLEX), HLC_IOCTL_ARG_NONE);
#endif
#ifdef FIONCLEX
    EXPECT_EQ(HlcIoctlArgKind(FIONCLEX), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCEXCL
    EXPECT_EQ(HlcIoctlArgKind(TIOCEXCL), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCNXCL
    EXPECT_EQ(HlcIoctlArgKind(TIOCNXCL), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCNOTTY
    EXPECT_EQ(HlcIoctlArgKind(TIOCNOTTY), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCSBRK
    EXPECT_EQ(HlcIoctlArgKind(TIOCSBRK), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCCBRK
    EXPECT_EQ(HlcIoctlArgKind(TIOCCBRK), HLC_IOCTL_ARG_NONE);
#endif
#ifdef TIOCVHANGUP
    EXPECT_EQ(HlcIoctlArgKind(TIOCVHANGUP), HLC_IOCTL_ARG_NONE);
#endif
}

/* ****************************************************************************
测试用例描述:ioctl 第三参数为 int 的操作分类
预期结果:全部返回 HLC_IOCTL_ARG_INT
**************************************************************************** */
TEST(HlcVargTest, IOCTL_KIND_INT)
{
#ifdef TCXONC
    EXPECT_EQ(HlcIoctlArgKind(TCXONC), HLC_IOCTL_ARG_INT);
#endif
#ifdef TCFLSH
    EXPECT_EQ(HlcIoctlArgKind(TCFLSH), HLC_IOCTL_ARG_INT);
#endif
#ifdef TCSBRK
    EXPECT_EQ(HlcIoctlArgKind(TCSBRK), HLC_IOCTL_ARG_INT);
#endif
#ifdef TIOCSCTTY
    EXPECT_EQ(HlcIoctlArgKind(TIOCSCTTY), HLC_IOCTL_ARG_INT);
#endif
}

/* ****************************************************************************
测试用例描述:FIO/TC/TIOC 传统指针操作（方向位为 _IOC_NONE 但携带指针）
预期结果:全部返回 HLC_IOCTL_ARG_PTR
**************************************************************************** */
TEST(HlcVargTest, IOCTL_KIND_LEGACY_PTR)
{
#ifdef FIONBIO
    EXPECT_EQ(HlcIoctlArgKind(FIONBIO), HLC_IOCTL_ARG_PTR);
#endif
#ifdef FIOASYNC
    EXPECT_EQ(HlcIoctlArgKind(FIOASYNC), HLC_IOCTL_ARG_PTR);
#endif
#ifdef FIONREAD
    EXPECT_EQ(HlcIoctlArgKind(FIONREAD), HLC_IOCTL_ARG_PTR);
#endif
#ifdef FIOSETOWN
    EXPECT_EQ(HlcIoctlArgKind(FIOSETOWN), HLC_IOCTL_ARG_PTR);
#endif
#ifdef FIOGETOWN
    EXPECT_EQ(HlcIoctlArgKind(FIOGETOWN), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TCGETS
    EXPECT_EQ(HlcIoctlArgKind(TCGETS), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TCSETS
    EXPECT_EQ(HlcIoctlArgKind(TCSETS), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TCSETSW
    EXPECT_EQ(HlcIoctlArgKind(TCSETSW), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TCSETSF
    EXPECT_EQ(HlcIoctlArgKind(TCSETSF), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCOUTQ
    EXPECT_EQ(HlcIoctlArgKind(TIOCOUTQ), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCSPGRP
    EXPECT_EQ(HlcIoctlArgKind(TIOCSPGRP), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCGPGRP
    EXPECT_EQ(HlcIoctlArgKind(TIOCGPGRP), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCGSID
    EXPECT_EQ(HlcIoctlArgKind(TIOCGSID), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCGWINSZ
    EXPECT_EQ(HlcIoctlArgKind(TIOCGWINSZ), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCSWINSZ
    EXPECT_EQ(HlcIoctlArgKind(TIOCSWINSZ), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCSETD
    EXPECT_EQ(HlcIoctlArgKind(TIOCSETD), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCGETD
    EXPECT_EQ(HlcIoctlArgKind(TIOCGETD), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCPKT
    EXPECT_EQ(HlcIoctlArgKind(TIOCPKT), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCSTI
    EXPECT_EQ(HlcIoctlArgKind(TIOCSTI), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCMGET
    EXPECT_EQ(HlcIoctlArgKind(TIOCMGET), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCMSET
    EXPECT_EQ(HlcIoctlArgKind(TIOCMSET), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCMBIS
    EXPECT_EQ(HlcIoctlArgKind(TIOCMBIS), HLC_IOCTL_ARG_PTR);
#endif
#ifdef TIOCMBIC
    EXPECT_EQ(HlcIoctlArgKind(TIOCMBIC), HLC_IOCTL_ARG_PTR);
#endif
}

/* ****************************************************************************
测试用例描述:未收录的传统 ioctl op
预期结果:返回 HLC_IOCTL_ARG_RAW（不猜测方向位，按 ABI 参数槽透传）
**************************************************************************** */
TEST(HlcVargTest, IOCTL_KIND_UNKNOWN_RAW)
{
    const unsigned long int unknownOp = 0xDEADBEEFUL;
    EXPECT_EQ(HlcIoctlArgKind(unknownOp), HLC_IOCTL_ARG_RAW);
    EXPECT_EQ(HlcIoctlArgKind(0UL), HLC_IOCTL_ARG_RAW);
}
