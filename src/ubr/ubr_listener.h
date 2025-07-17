/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_LISTENER_H_
#define UBR_LISTENER_H_

#include <stdint.h>
#include "ubr_trx.h"
#include "shm_def.h"
#include "ubr_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TagUbrListenerData {
    uint32_t dataQLength;
    char name[SHM_MAX_NAME_BUFF_LEN];
} UbrListenerData;

typedef struct TagUbrListener {
    SHM *listenerAddrInfo;
    uint32_t listenerMgrIndex;
} UbrListener;

/**
 * @description: 申请Listener的共享内存并完成映射, 并将创建的Listener添加到ubrMgr中
 * @param *listenerName [in] 创建ListenQ的共享内存
 * @return 创建成功返回UbrListener*，创建失败返回NULL
 */
UbrListener *UbrListenerCreate(const char *listenerName);

/**
 * @description: 释放Listener申请的共享内存资源
 * @param *listener [in] 待销毁的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrListenerDestory(UbrListener *listener);

/**
 * @description: 接收client端建链请求
 * @param *listener [in] 检查该listener上是否有建链请求
 * @param *ubrTrx [in/out] 建链成功后，用于消息收发的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrListenerAccept(UbrListener *listener, UbrTrx *ubrTrx);

#ifdef __cplusplus
}
#endif
#endif // UBR_LISTENER_H_