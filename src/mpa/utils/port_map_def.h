/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: portMap的结构定义头文件。
* Created: 2025/10/18
*/

#ifndef PORT_MAP_DEF_H_
#define PORT_MAP_DEF_H_
#include <stdint.h>

typedef struct {
    uint8_t *tcpMap;
    uint8_t *udpMap;
    uint32_t capacity;
} PortMap;

#endif // PORT_MAP_DEF_H_