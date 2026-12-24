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

#include "hlc_varg.h"

#include <stdint.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/sockios.h>

static bool HlcFcntlArgIsNone(int cmd)
{
    switch (cmd) {
        case F_GETFD:
        case F_GETFL:
        case F_GETOWN:
#ifdef F_GETSIG
        case F_GETSIG:
#endif
#ifdef F_GETLEASE
        case F_GETLEASE:
#endif
#ifdef F_GETPIPE_SZ
        case F_GETPIPE_SZ:
#endif
#ifdef F_GET_SEALS
        case F_GET_SEALS:
#endif
            return true;
        default:
            return false;
    }
}

static bool HlcFcntlArgIsInt(int cmd)
{
    switch (cmd) {
        case F_DUPFD:
        case F_SETFD:
        case F_SETFL:
        case F_SETOWN:
#ifdef F_DUPFD_CLOEXEC
        case F_DUPFD_CLOEXEC:
#endif
#ifdef F_DUPFD_QUERY
        case F_DUPFD_QUERY:
#endif
#ifdef F_SETSIG
        case F_SETSIG:
#endif
#ifdef F_SETLEASE
        case F_SETLEASE:
#endif
#ifdef F_NOTIFY
        case F_NOTIFY:
#endif
#ifdef F_SETPIPE_SZ
        case F_SETPIPE_SZ:
#endif
#ifdef F_ADD_SEALS
        case F_ADD_SEALS:
#endif
            return true;
        default:
            return false;
    }
}

static bool HlcFcntlArgIsPtr(int cmd)
{
    /*
     * flock64 命令使用 if 处理，避免某些平台上
     * F_GETLK64 == F_GETLK 等情况导致 switch case 重复。
     */
#if defined(F_GETLK64) && defined(F_SETLK64) && defined(F_SETLKW64)
    if (cmd == F_GETLK64 ||
        cmd == F_SETLK64 ||
        cmd == F_SETLKW64) {
        return true;
    }
#endif

    switch (cmd) {
        case F_GETLK:
        case F_SETLK:
        case F_SETLKW:
#if defined(F_OFD_GETLK) && defined(F_OFD_SETLK) && defined(F_OFD_SETLKW)
        case F_OFD_GETLK:
        case F_OFD_SETLK:
        case F_OFD_SETLKW:
#endif
#if defined(F_GETOWN_EX) && defined(F_SETOWN_EX)
        case F_GETOWN_EX:
        case F_SETOWN_EX:
#endif
#ifdef F_GETOWNER_UIDS
        case F_GETOWNER_UIDS:
#endif
#if defined(F_GET_RW_HINT) && defined(F_SET_RW_HINT) && \
        defined(F_GET_FILE_RW_HINT) && defined(F_SET_FILE_RW_HINT)
        case F_GET_RW_HINT:
        case F_SET_RW_HINT:
        case F_GET_FILE_RW_HINT:
        case F_SET_FILE_RW_HINT:
#endif
#if defined(F_GETDELEG) && defined(F_SETDELEG)
        case F_GETDELEG:
        case F_SETDELEG:
#endif
            return true;
        default:
            return false;
    }
}

enum HlcArgKind HlcFcntlArgKind(int cmd)
{
    if (HlcFcntlArgIsNone(cmd)) {
        return HLC_ARG_NONE;
    }
    if (HlcFcntlArgIsInt(cmd)) {
        return HLC_ARG_INT;
    }
    if (HlcFcntlArgIsPtr(cmd)) {
        return HLC_ARG_PTR;
    }
    /*
     * 未知命令不能默认读取参数：
     * 它可能是无参调用，也可能是运行环境新增的有参命令。
     * 新增需要支持的命令时，应同步补充到上面的分类表。
     */
    return HLC_ARG_UNKNOWN;
}

static bool HlcTakeArgByKind(enum HlcArgKind kind, va_list ap,
                             unsigned long *arg)
{
    *arg = 0;

    switch (kind) {
        case HLC_ARG_NONE:
            return true;

        case HLC_ARG_INT:
            /*
             * 先按 int 取出，再转换为内部使用的 unsigned long。
             * 经 long 转换可明确保留 F_SETOWN 等负值的符号扩展语义。
             */
            *arg = (unsigned long)(long)va_arg(ap, int);
            return true;

        case HLC_ARG_PTR: {
            void *ptr = va_arg(ap, void *);
            *arg = (unsigned long)(uintptr_t)ptr;
            return true;
        }

        case HLC_ARG_UNKNOWN:
        default:
            return false;
    }
}

bool HlcTakeFcntlArg(int cmd, va_list ap, unsigned long *arg)
{
    return HlcTakeArgByKind(HlcFcntlArgKind(cmd), ap, arg);
}

/* 传统 sockios 操作（非 _IOC 编码）均携带 struct ifreq 等指针参数。 */
static bool HlcIoctlArgIsSockioPtr(unsigned long int op)
{
    switch (op) {
        case SIOCGIFNAME:
        case SIOCGIFFLAGS:
        case SIOCSIFFLAGS:
        case SIOCGIFADDR:
        case SIOCSIFADDR:
        case SIOCGIFDSTADDR:
        case SIOCSIFDSTADDR:
        case SIOCGIFBRDADDR:
        case SIOCSIFBRDADDR:
        case SIOCGIFNETMASK:
        case SIOCSIFNETMASK:
        case SIOCGIFMTU:
        case SIOCSIFMTU:
        case SIOCGIFHWADDR:
        case SIOCSIFHWADDR:
        case SIOCGIFINDEX:
        case SIOCADDMULTI:
        case SIOCDELMULTI:
#ifdef SIOCGPGRP
        case SIOCGPGRP:
#endif
#ifdef SIOCATMARK
        case SIOCATMARK:
#endif
#ifdef SIOCOUTQNSD
        case SIOCOUTQNSD:
#endif
#ifdef SIOCGSTAMP
        case SIOCGSTAMP:
#endif
#ifdef SIOCGSTAMPNS
        case SIOCGSTAMPNS:
#endif
#ifdef SIOCETHTOOL
        case SIOCETHTOOL:
#endif
            return true;
        default:
            return false;
    }
}

/* 常见无第三参数的 ioctl 操作。 */
static bool HlcIoctlArgIsNone(unsigned long int op)
{
    switch (op) {
#ifdef FIOCLEX
        case FIOCLEX:
#endif
#ifdef FIONCLEX
        case FIONCLEX:
#endif
#ifdef TIOCEXCL
        case TIOCEXCL:
#endif
#ifdef TIOCNXCL
        case TIOCNXCL:
#endif
#ifdef TIOCNOTTY
        case TIOCNOTTY:
#endif
#ifdef TIOCSBRK
        case TIOCSBRK:
#endif
#ifdef TIOCCBRK
        case TIOCCBRK:
#endif
#ifdef TIOCVHANGUP
        case TIOCVHANGUP:
#endif
            return true;
        default:
            return false;
    }
}

/* 第三参数按 int 值传递的 ioctl 操作。 */
static bool HlcIoctlArgIsInt(unsigned long int op)
{
    switch (op) {
#ifdef TCXONC
        case TCXONC:
#endif
#ifdef TCFLSH
        case TCFLSH:
#endif
#ifdef TCSBRK
        case TCSBRK:
#endif
#ifdef TIOCSCTTY
        case TIOCSCTTY:
#endif
            return true;
        default:
            return false;
    }
}

/* 常见传统操作（FIO 与 TC 系列）：方向位可能为 _IOC_NONE，但实际携带指针。 */
static bool HlcIoctlArgIsPtrFio(unsigned long int op)
{
    switch (op) {
#ifdef FIONBIO
        case FIONBIO:
#endif
#ifdef FIOASYNC
        case FIOASYNC:
#endif
#ifdef FIONREAD
        case FIONREAD:
#endif
#ifdef FIOSETOWN
        case FIOSETOWN:
#endif
#ifdef FIOGETOWN
        case FIOGETOWN:
#endif
#ifdef TCGETS
        case TCGETS:
#endif
#ifdef TCSETS
        case TCSETS:
#endif
#ifdef TCSETSW
        case TCSETSW:
#endif
#ifdef TCSETSF
        case TCSETSF:
#endif
            return true;
        default:
            return false;
    }
}

/* 常见传统终端操作（TIOC* 基础集）。 */
static bool HlcIoctlArgIsPtrTty(unsigned long int op)
{
    switch (op) {
#ifdef TIOCOUTQ
        case TIOCOUTQ:
#endif
#ifdef TIOCSPGRP
        case TIOCSPGRP:
#endif
#ifdef TIOCGPGRP
        case TIOCGPGRP:
#endif
#ifdef TIOCGSID
        case TIOCGSID:
#endif
#ifdef TIOCGWINSZ
        case TIOCGWINSZ:
#endif
#ifdef TIOCSWINSZ
        case TIOCSWINSZ:
#endif
#ifdef TIOCSETD
        case TIOCSETD:
#endif
#ifdef TIOCGETD
        case TIOCGETD:
#endif
#ifdef TIOCPKT
        case TIOCPKT:
#endif
#ifdef TIOCSTI
        case TIOCSTI:
#endif
            return true;
        default:
            return false;
    }
}

/* 常见传统调制解调器操作（TIOCM*）。 */
static bool HlcIoctlArgIsPtrModem(unsigned long int op)
{
    switch (op) {
#ifdef TIOCMGET
        case TIOCMGET:
#endif
#ifdef TIOCMSET
        case TIOCMSET:
#endif
#ifdef TIOCMBIS
        case TIOCMBIS:
#endif
#ifdef TIOCMBIC
        case TIOCMBIC:
#endif
            return true;
        default:
            return false;
    }
}

enum HlcIoctlArgKind HlcIoctlArgKind(unsigned long int op)
{
    if (HlcIoctlArgIsSockioPtr(op)) {
        return HLC_IOCTL_ARG_PTR;
    }
    if (HlcIoctlArgIsNone(op)) {
        return HLC_IOCTL_ARG_NONE;
    }
    if (HlcIoctlArgIsInt(op)) {
        return HLC_IOCTL_ARG_INT;
    }
    if (HlcIoctlArgIsPtrFio(op) || HlcIoctlArgIsPtrTty(op) ||
        HlcIoctlArgIsPtrModem(op)) {
        return HLC_IOCTL_ARG_PTR;
    }
    /*
     * 未收录的 op 不能按方向位猜测参数类型：_IOC_WRITE 只表示数据方向，驱动仍可能
     * 传入 int 等标量；传统数值 op 的方向位也没有语义。这里返回 RAW，由拦截器把
     * 第三个参数按 ABI 参数槽原样透传（不解释为指针、不解引用），既避免类型混淆，
     * 也避免对未识别的 _IOC_NONE 传统 op 误返回 ENOTTY。
     */
    return HLC_IOCTL_ARG_RAW;
}
