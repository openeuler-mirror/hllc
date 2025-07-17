/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_MGR_H_
#define UBR_MGR_H_

#include <stdint.h>

#include "ubr_trx.h"
#include "ubr_listener.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct TagUbrMgr {
    uint32_t trxNum;
    uint32_t trxCap;
    uint32_t listenerNum;
    uint32_t listenerCap;
    UbrTrx **trxMgr;
    UbrListener **listenerMgr;
} UbrMgr;


/**
 * @description: 对ubrMgr进行初始化
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrMgrInit();

/**
 * @description: 释放ubrMgr的资源
 * @param *trx [in] 要释放的trx
 * @return
 */
void UbrMgrFini(UbrTrx *trx);

/**
 * @description: 添加trx到ubrMgr中
 * @param *trx [in] 待添加的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AddUbrToMgr(UbrTrx *trx);


/**
 * @description: 将trx从ubrMgr中去除
 * @param *trx [in] 带去除的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE RemoveUbrFromMgr(UbrTrx *trx);

/**
 * @description: 添加listener到ubrMgr中
 * @param *listener [in] 待添加的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AddUbrListenerToMgr(UbrListener *listener);

/**
 * @description: 将listener从ubrMgr中去除
 * @param *listener [in] 待去除的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE RemoveUbrListenerFromMgr(UbrListener *listener);


#ifdef __cplusplus
}
#endif

#endif // UBR_MGR_H_