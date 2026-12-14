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
#ifndef HLC_VARG_H
#define HLC_VARG_H

#include <stdarg.h>
#include <stdbool.h>

/* fcntl/fcntl64 第三参数类型。 */
enum HlcArgKind {
    HLC_ARG_NONE = 0,   /* 无第三参数 */
    HLC_ARG_INT,        /* 第三参数为 int */
    HLC_ARG_PTR,        /* 第三参数为指针 */
    HLC_ARG_UNKNOWN     /* 未识别，不允许盲目 va_arg */
};

/* ioctl 第三参数类型。 */
enum HlcIoctlArgKind {
    HLC_IOCTL_ARG_NONE = 0, /* 无第三参数 */
    HLC_IOCTL_ARG_INT,      /* 第三参数为 int */
    HLC_IOCTL_ARG_PTR,      /* 第三参数为指针 */
    HLC_IOCTL_ARG_RAW,      /* 未识别 op：不猜测类型，按 ABI 参数槽原样透传 */
    HLC_IOCTL_ARG_UNKNOWN   /* 保留：未识别且不允许读取参数 */
};

/* 返回 fcntl/fcntl64 命令对应的第三参数类型。 */
enum HlcArgKind HlcFcntlArgKind(int cmd);

/*
 * 按命令分类提取 fcntl/fcntl64 第三参数。
 *
 * 返回值：
 *   true  ：命令已识别，arg 已正确填写；无参命令的 arg 为 0。
 *   false ：命令未识别，没有执行 va_arg。
 */
bool HlcTakeFcntlArg(int cmd, va_list ap, unsigned long *arg);

/*
 * 返回 ioctl 操作对应的第三参数类型。
 * 对遵循 _IOC 编码的操作，以方向位为兜底；未识别的传统 op 返回 UNKNOWN。
 */
enum HlcIoctlArgKind HlcIoctlArgKind(unsigned long int op);

#endif /* HLC_VARG_H */
