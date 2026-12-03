/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef HLC_H_
#define HLC_H_

#ifdef __cplusplus
extern "C" {
#endif
// 对外接口头文件
int HlcInit(void);
void HlcFini(void);
/* 进程正在执行 HlcFini：此时断链/清理不应再等待对端握手（否则会被 disconnectTimeout 拖住）。 */
int HlcIsShuttingDown(void);
#ifdef __cplusplus
}
#endif
#endif // HLC_H_