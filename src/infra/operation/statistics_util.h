/*
* Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
* Description: statistics 内部方法
* Created: 2025/10/29
*/

#ifndef STATISTICS_UTILS_H_
#define STATISTICS_UTILS_H_
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC RETURN_CODE HlcStatPathCreate(const char* filePath);
STATIC char* HlcGetTimeStr(char *timeStr, size_t size, const char* format);
STATIC RETURN_CODE BackupStatFile(const char* fileBaseName, const char* fileExtension);
STATIC RETURN_CODE OpenAndLockFile(const char *fileBaseName, FILE **filePtr, uint32_t isLock);
STATIC RETURN_CODE UnlockAndCloseFile(FILE **filePtr, uint32_t isLock);

#ifdef __cplusplus
}
#endif
#endif // STATISTICS_UTILS_H_