/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef HLC_H_
#define HLC_H_

#ifdef __cplusplus
extern "C" {
#endif
 
// 对外接口头文件
int HlcInit(int flag);
void HlcFini();
 
#ifdef __cplusplus
}
#endif
#endif // HLC_H_