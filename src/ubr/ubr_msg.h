/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_MSG_H_
#define UBR_MSG_H_

#include "stdint.h"

#define UBR_MSG_HEADER_LEN 8
#define UBR_MSG_PAYLOAD_LEN 56

typedef enum {
    UBR_MSG_CHUNK_NONE = 0,
    UBR_MSG_CHUNK_EXIST = 1,
    UBR_MSG_CHUNK_EOF = 2
} UbrMsgHdrFlag;

typedef struct TagUbrMsgFormat {
    /*
    0: flag 表示该消息块的状态 UbrMsgHdrFlag
    1: cur 当前消息块已读的字节数
    2: 当前消息块中写入的有效数据长度
    */
    uint8_t header[UBR_MSG_HEADER_LEN];
    uint8_t payload[UBR_MSG_PAYLOAD_LEN];
} UbrMsgFormat;


#endif // UBR_MSG_H_