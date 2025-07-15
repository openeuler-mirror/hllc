/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */


#include <stdio.h>
#include <string.h>
#include "hlc.h"

void PrintHelp()
{
    printf("[Commamd]                                                        [Description]\n");
    printf("help                                                             print help Infomation\n");
    printf("hlcinit                                                          init hydra light core(temporary)\n");
    printf("ubrclient [connect/close] [ip:port]                              connect to/close ip:port with ubring\n");
    printf("ubrserver [listen/close] [ip:port]                               listen/close ip:port with ubring\n");
    printf("ubr [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with ubring\n");
    printf("tcpclient [connect/close] [ip:port]                              connect to/close ip:port with tcp\n");
    printf("tcpserver [listen/close] [ip:port]                               listen/close ip:port with tcp\n");
    printf("tcp [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with tcp\n");
    printf("udp [send/recv] [ip:port] [blocksize] [iops] [time]              send/recv data with udp\n");
    printf("udpmulticast recv [ip:port] [blocksize] [iops] [time]            recv data with udp multicast\n");
#ifndef POC
    printf("timeout [connect/close/send/recv] [time]                         inject timeout at specified stage\n");
#endif
}

int main(int argc, char *argv[])
{
    if (argc == 0) {
        PrintHelp();
    } else {
        // 后续删除help，填写实际命令
        if (strcmp(argv[0], "help")) {
            PrintHelp();
        } else {
            PrintHelp();
        }
    }
    return 0;
}