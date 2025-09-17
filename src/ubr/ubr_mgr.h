/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_MGR_H_
#define UBR_MGR_H_

#include <stdint.h>
#include <pthread.h>
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UBR_MGR_UNIT_FREE = 0,
    UBR_MGR_UNIT_USED = 1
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

typedef struct TagUbrLinkInfo {
    char connectName[SHM_MAX_NAME_BUFF_LEN];
    char listenerName[SHM_MAX_NAME_BUFF_LEN];
} UbrLinkInfo;

typedef struct TagUbrLinkInfoMgr {
    uint32_t linkNum;
    UbrLinkInfo* allLinkInfo;
    UbrMgrUnitStatus *linkMgrUnitStatus;
} UbrLinkInfoMgr;

extern pthread_mutex_t g_ubrTrxMgrMtx;
extern pthread_mutex_t g_ubrListenerMgrMtx;
extern UbrMgr g_ubrMgr;
extern UbrLinkInfoMgr g_linkInfoMgr;
 /**
  * @description: 获取recv最大处理的数据块后，更新tail
  * @param capacity [in] trx的dataQ总容量
  * @param *dealMsgMaxCnt [out] 最大处理的数据块
  * @return RETURN_CODE 成功返回0，失败返回对应错误码
  */
RETURN_CODE GetHlcDealMsgMaxCnt(const uint32_t capacity, uint32_t *dealMsgMaxCnt);

/**
 * @description: 对ubrMgr进行初始化
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrMgrInit(void);

/**
 * @description: 释放ubrMgr的资源
 * @return
 */
void UbrMgrFini(void);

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

void LinkInfoInit(void);
void LinkInfoFini(void);
void AcquireLinkInfoToMgr(const char* listenerName, UbrTrx *trx);
void ReleaseLinkInfoFromMgr(UbrTrx* trx);
#ifdef __cplusplus
}
#endif

#endif // UBR_MGR_H_