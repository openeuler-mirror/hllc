/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 * Description: UT helper: wait for pending async trx clear.
 */
#ifndef UBR_WAIT_UTIL_H_
#define UBR_WAIT_UTIL_H_

#include <unistd.h>
#include "common.h"
#include "ubr_trx.h"

/* 12_30 的 UT 销毁可能走独立线程；固定端口/固定 shm 名的用例需要等上一条
 * 异步清理结束后再 bind，避免 EADDRINUSE / "shm exists" 的随机失败。 */
static inline void WaitUbrAsyncClear(int timeoutMs = 5000)
{
    for (int i = 0; i < timeoutMs && ATOMIC_LOAD(g_ubrAsyncClearNum) > 0; ++i) {
        usleep(1000);
    }
}

#endif // UBR_WAIT_UTIL_H_
