/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: Timer Manager 头文件
* Created: 2025/07/10
 */

#ifndef HLC_PARSE_H_
#define HLC_PARSE_H_

#include "stdint.h"

#ifdef __cplusplus
extern "C" {
#endif

void PrintHelp();
int CheckIpport(char *name, char *ip, uint32_t *port);
int CheckArgc(int argc, int expect);
int ParseUbrArg(int argc, char *argv[]);
int ParseTcpArg(int argc, char *argv[]);
int ParseArgument(int argc, char *argv[]);

#ifdef __cplusplus
}
#endif
#endif