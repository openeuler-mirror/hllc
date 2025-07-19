/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_MGR_H_
#define UBR_MGR_H_

#include <stdint.h>

#include "ubr_trx.h"
#include "ubr_listener.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UBR_MGR_UNIT_FREE,
    UBR_MGR_UNIT_USED
} UbrMgrUnitStatus;

typedef struct TagUbrMgr {
    uint32_t trxNum;
    uint32_t trxCap;
    uint32_t listenerNum;
    uint32_t listenerCap;
    UbrTrx *trxMgr;
    UbrListener *listenerMgr;
    UbrMgrUnitStatus *trxMgrUnitStatus;
    UbrMgrUnitStatus *listenerMgrUnitStatus;
} UbrMgr;


/**
 * @description: 对ubrMgr进行初始化
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrMgrInit();

/**
 * @description: 释放ubrMgr的资源
 * @return
 */
void UbrMgrFini();

/**
 * @description: 尝试从trxMgr中获取一个可用的trx
 * @param **trx [out] 仅初始化，可使用的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AcquireUbrTrxFromMgr(UbrTrx **trx);

/**
 * @description: 释放当前trx在ubrMgr中所占用的资源
 * @param *trx [in] 待释放的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ReleaseUbrTrxFromMgr(UbrTrx *trx);

/**
 * @description: 尝试从listenerMgr中获取一个可用的listener
 * @param **listener [out] 仅初始化，可使用的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE AcquireUbrListenerFromMgr(UbrListener **listener);

/**
 * @description: 释放当前listener在listenerMgr中所占用的资源
 * @param *listener [in] 待释放的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE ReleaseUbrListenerFromMgr(UbrListener *listener);


#ifdef __cplusplus
}
#endif

#endif // UBR_MGR_H_