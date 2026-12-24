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

#include <stdio.h>
#include <time.h>
#include <dlfcn.h>
#include "log.h"
#include "common.h"

/*
 * 获取当前字符串形式的时间戳
 * timeStr [in/out] 字符串时间戳缓冲区
 * size [in] 字符串时间戳缓冲区大小
 * format [in]日期格式化字符串
 */
char* HlcGetTimeStr(char *timeStr, size_t size, const char* format)
{
    if (timeStr == NULL || size < MAX_TIME_STRING_SIZE || format == NULL) {
        HLC_LOG_ERROR("HlcGetTimeStr failed, invalid param.");
        return NULL;
    }

    time_t rawtime;
    struct tm tmStruct;

    if (time(&rawtime) < 0) {
        HLC_LOG_ERROR("HlcGetTimeStr failed, get time failed.");
        return NULL;
    }
    if (localtime_r(&rawtime, &tmStruct) == NULL) {
        HLC_LOG_ERROR("HlcGetTimeStr failed, localtime_r failed.");
        return NULL;
    }

    if (strftime(timeStr, size, format, &tmStruct) == 0) {
        HLC_LOG_ERROR("HlcGetTimeStr failed, strftime failed.");
        return NULL;
    }

    return timeStr;
}

RETURN_CODE CheckFn(void *dlhandle, const void *fn, const char *name)
{
    if (fn == NULL) {
        HLC_LOG_ERROR("dlsym failed for function: %s", name);
        dlclose(dlhandle);
        return HLC_ERR;
    }
    return HLC_OK;
}
