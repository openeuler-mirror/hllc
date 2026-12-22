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

#ifndef UBR_MSG_H_
#define UBR_MSG_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UBR_MSG_HEADER_LEN 8
#define UBR_MSG_PAYLOAD_LEN 56

#define UBR_MSG_DATA_CHUNK_SIZE 64
#define UBR_MSG_META_CHUNK_SIZE 64

#define UBR_MSG_FLAG_INDEX 0
#define UBR_MSG_LEN_INDEX 1
#define UBR_MSG_CUR_INDEX 2
#define UBR_MSG_CHUNK_NUM_INDEX 4
#define UBR_MSG_HDR_SHIFT_BASE 8

#define UBR_MSG_TYPE_INLINE      0x00  // 0xxx xxxx : Inline 消息
#define UBR_MSG_TYPE_MULTIBLOCK  0x80  // 1xxx xxxx : MultiBlock Meta 块

typedef enum {
    UBR_MSG_CHUNK_NONE = 0,
    UBR_MSG_CHUNK_EXIST = 1,
    UBR_MSG_CHUNK_EOF = 2,
    UBR_MULTI_BLOCK_EXIST = (UBR_MSG_CHUNK_EXIST | UBR_MSG_TYPE_MULTIBLOCK),
    UBR_MULTI_BLOCK_EOF = (UBR_MSG_CHUNK_EOF | UBR_MSG_TYPE_MULTIBLOCK),
} UbrMsgHdrFlag;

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

static inline uint32_t CalcUbrMsgChunkCnt(uint64_t bufLen)
{
    /* 先除后加余数修正，全程无加法溢出路径 */
    return (uint32_t)(bufLen / UBR_MSG_PAYLOAD_LEN + (bufLen % UBR_MSG_PAYLOAD_LEN != 0U));
}

typedef struct __attribute__((aligned(64))) TagUbrMultiBlockMeta {
    uint8_t flag;
    uint32_t totalChunkCnt;
    uint32_t msgLen;
    uint32_t metaBlockCnt;
} UbrMultiBlockMeta;

typedef struct __attribute__((aligned(64))) TagUbrMultiBlockChunk {
    uint8_t data[UBR_MSG_DATA_CHUNK_SIZE];
} UbrMultiBlockChunk;

static inline uint32_t CalcUbrMultiBlockChunkCnt(uint64_t totalLen)
{
    return (uint32_t)(totalLen / UBR_MSG_DATA_CHUNK_SIZE + (totalLen % UBR_MSG_DATA_CHUNK_SIZE != 0U));
}


#ifdef __cplusplus
}
#endif
#endif // UBR_MSG_H_