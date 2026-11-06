/*
* Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
* Description: ubr_listener 内部方法
*/
#ifndef UBR_LISTENER_UTIL_H_
#define UBR_LISTENER_UTIL_H_

#include "common.h"
#include "ubr_listener.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC RETURN_CODE ApplyAcceptLocalShm(UbrListenerData *listenerData, SHM *localTrxShm);
STATIC RETURN_CODE CheckListenerAcceptParam(UbrListener *listener, UbrListenerData *curlistenerData);
STATIC RETURN_CODE UbrServerTrxInit(UbrTrx *trx, SHM *localShm, SHM *remoteShm, SHM *localMetaShm, SHM *remoteMetaShm,
    const UbrListenerData *listenerData);
STATIC bool UbrListenerForkIsLast(UbrListener *listener);

#ifdef __cplusplus
}
#endif
#endif
