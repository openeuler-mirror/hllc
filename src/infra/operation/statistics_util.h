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

#ifndef STATISTICS_UTILS_H_
#define STATISTICS_UTILS_H_
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC RETURN_CODE HlcStatPathCreate(const char* filePath);
STATIC RETURN_CODE BackupStatFile(const char* fileBaseName, const char* fileExtension);
STATIC RETURN_CODE OpenAndLockFile(const char *fileBaseName, FILE **filePtr, uint32_t isLock);
STATIC RETURN_CODE UnlockAndCloseFile(FILE **filePtr, uint32_t isLock);

#ifdef __cplusplus
}
#endif
#endif // STATISTICS_UTILS_H_