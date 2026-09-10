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

#define UBR_MULTI_BLOCK_CHUNK_SIZE 64
#define UBR_MULTI_BLOCK_META_LEN 64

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

#define UBR_MSG_TYPE_INLINE      0x00  // 0xxx xxxx : Inline 消息
#define UBR_MSG_TYPE_MULTIBLOCK  0x80  // 1xxx xxxx : MultiBlock Meta 块
#define UBR_MULTI_BLOCK_FLAG     (UBR_MSG_CHUNK_EXIST | UBR_MSG_TYPE_MULTIBLOCK)
#define UBR_MULTI_BLOCK_EOF      (UBR_MSG_CHUNK_EOF | UBR_MSG_TYPE_MULTIBLOCK)

typedef struct TagUbrMsgPayload {
    uint8_t inner[UBR_MSG_PAYLOAD_LEN];
} UbrMsgPayload;

typedef struct __attribute__((aligned(64))) TagUbrMsgFormat {
    /*
    0: flag 表示该消息块的状态 UbrMsgHdrFlag
    1: len 当前消息块中写入的有效数据长度
    2: cur 当前消息块已读的字节数
    */
    uint8_t header[UBR_MSG_HEADER_LEN];
    UbrMsgPayload payload;
} UbrMsgFormat;

static inline uint32_t CalcUbrMsgChunkCnt(uint32_t bufLen)
{
    uint32_t msgChunkNum = (bufLen + UBR_MSG_PAYLOAD_LEN - 1) / UBR_MSG_PAYLOAD_LEN;
    return msgChunkNum;
}

typedef struct __attribute__((aligned(64))) TagUbrMultiBlockMeta {
    uint8_t  flag;
    uint32_t totalLen;
    uint32_t payloadStartPos;
    uint32_t completedChunks;
} UbrMultiBlockMeta;


typedef struct __attribute__((aligned(64))) TagUbrMultiBlockChunk {
    uint8_t data[UBR_MULTI_BLOCK_CHUNK_SIZE];
} UbrMultiBlockChunk;


#define UBR_MULTI_BLOCK_EXTRA_CHUNK 1 // 消息初始会发送一个Meta块作为通知

static inline uint32_t CalcUbrMultiBlockChunkCnt(uint32_t totalLen)
{
    return (totalLen + UBR_MULTI_BLOCK_CHUNK_SIZE - 1) / UBR_MULTI_BLOCK_CHUNK_SIZE;
}

static inline uint32_t CalcUbrMultiBlockTotalCnt(uint32_t totalLen)
{
    return CalcUbrMultiBlockChunkCnt(totalLen) + UBR_MULTI_BLOCK_EXTRA_CHUNK;
}


#ifdef __cplusplus
}
#endif
#endif // UBR_MSG_H_