/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#ifndef UBR_TRX_H_
#define UBR_TRX_H_

#include <stdint.h>
#include "shm_def.h"
#include "common.h"

typedef enum {
    UBR_STATE_NONE,
    UBR_STATE_CONNECTED,
    UBR_STATE_CLOSING,
    UBR_STATE_CLOSED
} EventQState;

typedef struct TagUbrDataStatusQ {
    uint32_t tail;
    SHM *statusMemInfo;
} UbrDataStatusQ;

typedef struct TagUbrEventQ {
    EventQState flag;
    SHM *eventMemInfo;
} UbrEventQ;

typedef struct TagUbrDataQ {
    uint32_t dataLength;
    SHM *dataMemInfo;
} UbrDataQ;

typedef struct TagUbrTx {
    UbrDataQ remoteDataQ;
    UbrEventQ remoteRxEventQ;
    UbrDataStatusQ localDataStatusQ;
    UbrEventQ localTxEventQ;
    uint32_t writePos;
} UbrTx;

typedef struct TagUbrRx {
    UbrDataQ localDataQ;
    UbrEventQ localRxEventQ;
    UbrDataStatusQ remoteDataStatusQ;
    UbrEventQ remoteTxEventQ;
    uint32_t readPos;
} UbrRx;

typedef struct TagUbrTrx {
    UbrTx ubrTx;
    UbrRx ubrRx;
    uint32_t ubrId;
    uint32_t trxMgrIndex;
} UbrTrx;


/**
 * @description: 发起ubr建链，创建用于通信的trx
 * @param *remoteName [in] 映射listener端的共享内存信息
 * @param *localName [in] 创建并映射本端的共享内存
 * @param *ubrTrx [in/out] 建链成功后，用于消息收发的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxConnect(const char *listenerName, const char *localName, UbrTrx *ubrTrx);

/**
 * @description: 发起ubr断链，回收trx的资源
 * @param *trx [in] 待关闭的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxClose(UbrTrx *trx);

/**
 * @description: 将buf数据写入到tx的remoteDataQ中
 * @param *trx [in] 通信的trx
 * @param *buf [in] 待发送的数据
 * @param len [in] 数据长度
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxSend(UbrTrx *trx, const uint8_t *buf, int len);

/**
 * @description: 从rx的localDataQ中读取数据到buf中
 * @param *trx [in] 通信的trx
 * @param *buf [in/out] 接收数据的buf
 * @param len [in] buf长度
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxRecv(UbrTrx *trx, uint8_t *buf, int len);

#endif // UBR_TRX_H_