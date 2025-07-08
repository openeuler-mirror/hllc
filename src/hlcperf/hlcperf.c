/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */


#include <stdio.h>
#include <string.h>
#include "hlc.h"

void PrintHelp()
{
    printf("[Commamd]  [Description]\n");
    printf("help       print help Infomation\n");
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