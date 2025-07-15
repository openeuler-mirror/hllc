/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025-2025. All rights reserved.
*/

#ifndef SHM_DEF_H_
#define SHM_DEF_H_

#include <stdint.h>

#define SHM_MAX_NAME_BUFF_LEN 128 // 127 char + \0

typedef enum { SHM_TYPE_UB, SHM_TYPE_IPC } SHM_TYPE;

typedef struct {
    uint8_t* addr; // shm地址
    size_t len; // shm长度
    uint16_t memid; // shm的memid
    char name[SHM_MAX_NAME_BUFF_LEN];
} SHM;

#endif // SHM_DEF_H_