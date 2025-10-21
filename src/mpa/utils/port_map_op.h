/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: PortMap的操作头文件
* Created: 2025/10/18
*/

#ifndef PORT_MAP_OP_H_
#define PORT_MAP_OP_H_
#include "socket_def.h"
#include "port_map_def.h"

RETURN_CODE PortMapInit(void);

void PortMapDestroy(void);

RETURN_CODE GetAvailablePort(uint16_t *port, SOCKET_TYPE sockType);

RETURN_CODE ReleasePort(const uint16_t port, SOCKET_TYPE sockType);

RETURN_CODE TakePort(const uint16_t port, SOCKET_TYPE sockType);

#endif // PORT_MAP_OP_H_