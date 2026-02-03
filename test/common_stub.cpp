/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: 
* Created: 2026/01/31
*/
#include "common_stub.h"

int ReturnHlcError()
{
    return -1;
}
int ReturnShmExist()
{
    return -102;
}

int ReturnOsFail()
{
    return -1;
}

void * ReturnNull()
{
    return nullptr;
}
int ReturnHlcOk()
{
    return 0;
}