/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_MSG_H_
#define UBR_MSG_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UBR_MSG_HEADER_LEN 8
#define UBR_MSG_PAYLOAD_LEN 56
#define UBR_MSG_LEN (UBR_MSG_HEADER_LEN + UBR_MSG_PAYLOAD_LEN)

#define UBR_MSG_FLAG_INDEX 0
#define UBR_MSG_LEN_INDEX 1
#define UBR_MSG_CUR_INDEX 2
#define UBR_MSG_CHUNK_NUM_INDEX 4
#define UBR_MSG_HDR_SHIFT_BASE 8

typedef enum {
    UBR_MSG_CHUNK_NONE = 0,
    UBR_MSG_CHUNK_EXIST = 1,
    UBR_MSG_CHUNK_EOF = 2
} UbrMsgHdrFlag;

typedef struct TagUbrMsgPayload {
    uint8_t inner[UBR_MSG_PAYLOAD_LEN];
} UbrMsgPayload;

typedef struct __attribute__((aligned(64))) TagUbrMsgFormat {
    UbrMsgPayload payload;
    /*
    0: flag 表示该消息块的状态 UbrMsgHdrFlag
    1: len 当前消息块中写入的有效数据长度
    2: cur 当前消息块已读的字节数
    */
    uint8_t header[UBR_MSG_HEADER_LEN];
} UbrMsgFormat;

static inline uint32_t CalcUbrMsgChunkCnt(uint32_t bufLen)
{
    uint32_t msgChunkNum = (bufLen + UBR_MSG_PAYLOAD_LEN - 1) / UBR_MSG_PAYLOAD_LEN;
    return msgChunkNum;
}

#ifdef __cplusplus
}
#endif
#endif // UBR_MSG_H_