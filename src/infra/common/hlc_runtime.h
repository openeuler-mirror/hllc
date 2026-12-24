/*
 * Copyright (c) 2026 Huawei Technologies Co., Ltd.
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
 
#ifndef HLC_RUNTIME_H
#define HLC_RUNTIME_H
 
#include <stdbool.h>
#include "common.h"
 
#ifdef __cplusplus
extern "C" {
#endif
RETURN_CODE HlcRuntimeEnter(void);
void HlcRuntimeLeave(void);
bool HlcRuntimeIsExiting(void);
/* 登记 HlcFini 到 atexit。可重复调用：atexit 后进先出，用于调整 HlcFini 相对延迟加载
 * 第三方库（如 ubs_mem）自身 atexit 的执行顺序；HlcFini 内部用状态 CAS 保证只清理一次。 */
RETURN_CODE HlcAtexitRegister(void);
#ifdef __cplusplus
}
#endif
 
#endif