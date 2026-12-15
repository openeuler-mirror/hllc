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
