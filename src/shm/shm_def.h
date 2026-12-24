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

#ifndef SHM_DEF_H_
#define SHM_DEF_H_

#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>

#define PROT_READ 0x1 /* Page can be read.  */
#define PROT_WRITE 0x2 /* Page can be written.  */
#define PROT_EXEC 0x4 /* Page can be executed.  */
#define PROT_NONE 0x0 /* Page can not be accessed.  */
#define PROT_GROWSDOWN 0x01000000 /* Extend change to start of growsdown vma (mprotect only).  */
#define PROT_GROWSUP 0x02000000 /* Extend change to start of growsup vma (mprotect only).  */
/* Sharing types (must choose one and only one of these).  */
#define MAP_SHARED 0x01 /* Share changes.  */
#define MAP_PRIVATE 0x02 /* Changes are private.  */
#define SHM_MAX_NAME_BUFF_LEN 48 // byte, buffer size, ubsm_sdk need name to be below 48byte
#define SHM_MAX_NAME_LEN (SHM_MAX_NAME_BUFF_LEN - 1) // byte, string length
#define SHM_ALLOC_UNIT_SIZE (4 * 1024 * 1024) // 4MB

/*
 * 注意：枚举值必须显式指定，禁止重排/删除编号。
 * shm_type 是落盘的整型配置，数值语义一旦变化会导致存量配置静默串到其他后端。
 * SHM_TYPE_UB(0)：RackMem 后端已废弃（代码已移除），仅保留数值占位；
 * 配置为 0 时由 ShmMgrInit 显式报错拒绝。
 */
typedef enum {
    SHM_TYPE_UB = 0, // DEPRECATED: RackMem 后端已废弃，保留编号以兼容存量配置，配置为 0 将启动失败
    SHM_TYPE_IPC = 1,
    SHM_TYPE_UBS = 2,
    SHM_TYPE_UNSUPPORT = 3
} SHM_TYPE;

typedef struct {
    uint8_t *addr; // shm地址
    size_t len; // shm长度
    uint64_t memid; // shm的memid
    char name[SHM_MAX_NAME_BUFF_LEN];
    uint32_t fd;
} SHM;

typedef struct ShmListNode {
    SHM shm;
    struct ShmListNode *next;
    struct ShmListNode *prev;
} ShmListNode;

typedef struct {
    ShmListNode* head;
    ShmListNode* tail;
    size_t size;
    pthread_mutex_t shmLock;
} ShmList;
#endif // SHM_DEF_H_