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

#ifndef UBR_UTIL_H_
#define UBR_UTIL_H_
#include "common.h"
#include "ubr_trx.h"

#ifdef __cplusplus
extern "C" {
#endif

STATIC RETURN_CODE UbrTrxMapLocalShm(UbrTrx *trx, SHM *localShm);
STATIC RETURN_CODE UbrTrxMapRemoteShm(UbrTrx *trx, SHM *remoteShm);
STATIC RETURN_CODE ApplyAndMapLocalShm(UbrTrx *trx, SHM *localTrxShm, const char *localName);
STATIC RETURN_CODE ApplyAndMapRemoteShm(UbrTrx *trx, SHM *remoteTrxShm);

STATIC RETURN_CODE UbrTrxMapLocalMetaShm(UbrTrx *trx, SHM *localMetaShm);
STATIC RETURN_CODE UbrTrxMapRemoteMetaShm(UbrTrx *trx, SHM *remoteMetaShm);
STATIC RETURN_CODE ApplyAndMapLocalMetaShm(UbrTrx *trx, SHM *localMetaShm, SHM *localTrxShm);
STATIC RETURN_CODE ApplyAndMapRemoteMetaShm(UbrTrx *trx, SHM *remoteMetaShm);

STATIC RETURN_CODE UbrTrxConnectReq(SHM *listenerQShm, SHM *localTrxShm, UbrTrx *trx, const char *localName);
STATIC RETURN_CODE UbrMapRemoteShmAddTimer(SHM *localTrxShm, UbrTrx *trx, const char *localName);
STATIC RETURN_CODE UbrTrxWriteListenerQ(UbrTrx *trx, SHM *listenerQShm, SHM *localTrxShm,
    uint32_t connectTimeout, const char *localName);

#ifdef __cplusplus
}
#endif
#endif // UBR_UTIL_H_