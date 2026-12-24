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

#include "hlcparse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/history.h>
#include <arpa/inet.h>
#include <limits.h>
#include <pthread.h>
#include "securec.h"
#include "hlc.h"
#include "hlc_config.h"
#include "ubr_trx.h"
#include "ubr_listener.h"
#include "latency_mgr.h"
#include "statistics.h"
#include "tcp_socket_def.h"
#include "socket_def.h"
#include "socket_mgr.h"
#include "shm_mgr.h"

typedef struct {
    int valid;
    int type; // 0:UbrTrx 1:UbrListener
    UbrTrx *ubrTrx;
    UbrListener *listener;
} UbrTrxFdMapData;

#define UBR_RETRY_MAX_CNT 1000000  // UbrTrxSend/Recv重试上限，避免无限循环
#define UBR_RETRY_SLEEP_US 1       // 重试间隔

#define MAX_UBR_DATA_BUFLEN (64 * 1024 * 1024)
#define MAX_UBR_DATA_IOPS 100000000
#define MAX_UBR_DATA_TIMES 100000000

static RETURN_CODE ParseUbrDataParam(char *argv[], int *fd, uint32_t *buflen, uint32_t *iops, uint32_t *times)
{
    int buf = 0;
    int iop = 0;
    int cnt = 0;

    if (StrToInt(argv[1], fd) != HLC_OK || *fd < 0 || *fd >= MAX_FD) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return HLC_ERR;
    }
    if (StrToInt(argv[ARGS_NUM_2], &buf) != HLC_OK || buf <= 0 || buf > MAX_UBR_DATA_BUFLEN) {
        printf("Invalid argument: \"%s\", valid range (0, %d].\n", argv[ARGS_NUM_2], MAX_UBR_DATA_BUFLEN);
        return HLC_ERR;
    }
    if (StrToInt(argv[ARGS_NUM_3], &iop) != HLC_OK || iop < 0 || iop > MAX_UBR_DATA_IOPS) {
        printf("Invalid argument: \"%s\", valid range [0, %d].\n", argv[ARGS_NUM_3], MAX_UBR_DATA_IOPS);
        return HLC_ERR;
    }
    if (StrToInt(argv[ARGS_NUM_4], &cnt) != HLC_OK || cnt <= 0 || cnt > MAX_UBR_DATA_TIMES) {
        printf("Invalid argument: \"%s\", valid range (0, %d].\n", argv[ARGS_NUM_4], MAX_UBR_DATA_TIMES);
        return HLC_ERR;
    }
    *buflen = (uint32_t)buf;
    *iops = (uint32_t)iop;
    *times = (uint32_t)cnt;
    return HLC_OK;
}

static UbrTrxFdMapData g_ubrtrxFdMap[MAX_FD];
static uint32_t g_listenInitFd = 100;
static uint32_t g_connectInitFd = 120;
static uint32_t g_acceptInitFd = 140;
atomic_int g_readlineType;

void ExecuteSwitchDataCheck(int argc, char *argv[]);
void ExcuteConnect(int argc, char *argv[]);
void ExcuteListen(int argc, char *argv[]);
void ExcuteAccept(int argc, char *argv[]);
void ExcuteClose(int argc, char *argv[]);
void ExcuteShutdown(int argc, char *argv[]);
void ExcuteSend(int argc, char *argv[]);
void ExcuteRecv(int argc, char *argv[]);
void ExcuteRttc(int argc, char *argv[]);
void ExcuteRtts(int argc, char *argv[]);
void ExcuteTimeout(int argc, char *argv[]);
void ExcuteHelp(int argc, char *argv[]);

Command *g_commands = NULL;
Command g_commonCmds[] = {
    {"help", ExcuteHelp, "print help info"},
    {"exit", NULL, "exit CLI"},
    {NULL, NULL, NULL} // 结束标记
};

Command g_ubrCommands[] = {
    {"switchcheck", ExecuteSwitchDataCheck, "switchcheck [on/off]"},
    {"connect", ExcuteConnect, "connect [client_ip:client_port] [server_ip:server_port]->connectfd"},
    {"listen", ExcuteListen, "listen [server_ip:server_port]->listenfd"},
    {"accept", ExcuteAccept, "accept [listenfd]->acceptfd"},
    {"close", ExcuteClose, "close [connectfd/acceptfd/listenfd]"},
    {"shutdown", ExcuteShutdown, "shutdown [connectfd/acceptfd/listenfd] [how: 0:RD/1:WR/2:RDWR]"},
    {"send", ExcuteSend, "send [connectfd/acceptfd] [blocksize] [iops] [times]"},
    {"recv", ExcuteRecv, "recv [connectfd/acceptfd] [buflen] [iops] [times]"},
    {"rttc", ExcuteRttc, "rttc [connectfd/acceptfd] [blocksize] [iops] [times]"},
    {"rtts", ExcuteRtts, "rtts [connectfd/acceptfd] [buflen] [iops] [times]"},
    {"getshmaddr", ExcuteGetShmAddr, "getshmaddr [shmname]"},
    {"timeout", ExcuteTimeout, "timeout [1:connect front map/2:connect after map/3:accept front map"
        "/4:connect after map/5:close] [time]"},
    {NULL, NULL, NULL} // 结束标记
};

int CheckIpport(const char *name, char *ip, uint16_t *port, int isCheckUbr, SOCKET_TYPE type)
{
    char ipPort[MIN_IP_PORT_LENGTH];
    if (strncpy_s(ipPort, MIN_IP_PORT_LENGTH, name, strlen(name)) != HLC_OK) {
        printf("Error copying ipMask.\n");
        return HLC_ERR;
    }
    char *ipStr = strtok(ipPort, ":");
    char *portStr = strtok(NULL, ":");
    if (IsIpv4Str(ipStr) != HLC_OK) {
        printf("Invalid ip address. ipStr=%s\n", ipStr);
        return HLC_ERR;
    }

    if (portStr == NULL  || strlen(portStr) == 0) {
        printf("Invalid ip:port format.\n");
        return HLC_ERR;
    }
    int portValue = 0;
    if (StrToInt(portStr, &portValue) != HLC_OK || portValue < 0 || portValue > USHRT_MAX) {
        printf("Invalid port number: %s.\n", portStr);
        return HLC_ERR;
    }
    uint32_t portNum = (uint32_t)portValue;
    if (isCheckUbr && !IsPortIntercepted(portNum, type)) {
        printf("Invalid port number, portNum=%u.\n", portNum);
        return HLC_ERR;
    }

    if (!isCheckUbr && portNum > USHRT_MAX) {
        printf("Invalid port number, portNum=%u.\n", portNum);
        return HLC_ERR;
    }

    int ret = memcpy_s(ip, MAX_IP_LENGTH, ipStr, strlen(ipStr) + 1);
    if (ret != EOK) {
        printf("Ip memcpy failed.\n");
        return HLC_ERR;
    }
    *port = (uint16_t)portNum;
    return HLC_OK;
}

static int AddUbrTrxFdToMap(UbrTrx* ubrTrx, UbrListener* listener, const int initFd, const int type)
{
    if (ubrTrx == NULL && listener == NULL) {
        return -1;
    }
    for (int i = initFd; i < MAX_FD; ++i) {
        if (g_ubrtrxFdMap[i].valid == 0) {
            if (type == 0) {
                g_ubrtrxFdMap[i].valid = 1;
                g_ubrtrxFdMap[i].type = 0;
                g_ubrtrxFdMap[i].ubrTrx = ubrTrx;
            } else if (type == 1) {
                g_ubrtrxFdMap[i].valid = 1;
                g_ubrtrxFdMap[i].type = 1;
                g_ubrtrxFdMap[i].listener = listener;
            }
            return i;
        }
    }
    printf("ubrtrx fd map is full.\n");
    return -1;
}

static UbrTrxFdMapData* GetUbrDataTrxByFd(int sockfd)
{
    if (sockfd < 0 || sockfd >= MAX_FD) {
        printf("Invalid fd.\n");
        return NULL;
    }

    if (g_ubrtrxFdMap[sockfd].valid == 1) {
        return &g_ubrtrxFdMap[sockfd];
    }
    printf("Can not find ubr data by fd.\n");
    return NULL;
}

static int RemoveUbrTrxFdMap(int sockfd)
{
    if (sockfd < 0 || sockfd >= MAX_FD) {
        printf("Invalid fd.\n");
        return -1;
    }

    if (g_ubrtrxFdMap[sockfd].valid == 1) {
        if (g_ubrtrxFdMap[sockfd].type == 0) {
            g_ubrtrxFdMap[sockfd].ubrTrx = NULL;
        } else if (g_ubrtrxFdMap[sockfd].type == 1) {
            g_ubrtrxFdMap[sockfd].listener = NULL;
        }
        g_ubrtrxFdMap[sockfd].valid = 0;
        g_ubrtrxFdMap[sockfd].type = -1;
        return 0;
    }
    printf("Can not find ubrtrx by fd.\n");
    return -1;
}

void ExcuteConnect(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num\n");
        return;
    }
    char clientIp[MAX_IP_LENGTH] = {0};
    uint16_t clientPort = 0;
    char serverIp[MAX_IP_LENGTH] = {0};
    uint16_t serverPort = 0;
    if ((CheckIpport(argv[1], clientIp, &clientPort, 1, SOCKET_TYPE_TCP) != HLC_OK) ||
        (CheckIpport(argv[2], serverIp, &serverPort, 0, SOCKET_TYPE_TCP) != HLC_OK)) {  // 索引为2的参数
        printf("Invalid [ip:port] format.\n");
        return;
    }
    if (strncmp(clientIp, g_hlcConfig->ip, MAX_IP_LENGTH) != 0) {
        printf("Request ip not match hlc config ip, ipStr=%s, ipconfig=%s\n", clientIp, g_hlcConfig->ip);
        return;
    }
    // 初始化FdStat
    RETURN_CODE initFdRc = InitFdStats(0); // 当前默认为0
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }
    UbrTrx *clientTrx = NULL;
    RETURN_CODE rc = UbrTrxConnect(argv[2], argv[1], 0, &clientTrx, UBR_TRX, 0);
    if (rc == HLC_OK) {
        PrintfConnectDelay(0, UBR_CONNECT_LATENCY);
        int connectFd = AddUbrTrxFdToMap(clientTrx, NULL, g_connectInitFd, 0);
        printf("Connect to server [%s:%u] success, fd=%d.\n", serverIp, serverPort, connectFd);
        if (clientTrx != NULL) {
            printf("Export addr: %p, name: %s.\n", clientTrx->localShm.addr, clientTrx->localShm.name);
            printf("Import addr: %p, name: %s. \n", clientTrx->remoteShm.addr, clientTrx->remoteShm.name);
        }
    } else if (rc == HLC_ERR_TIMEOUT) {
        printf("Connect time out.\n");
    } else if (rc == SHM_ERR) {
        printf("ERROR Listener ip:port=%s.\n", argv[ARGS_NUM_2]);
    } else if (rc == SHM_ERR_EXIST) {
        printf("Connect %s exist.\n", argv[1]);
    } else {
        printf("Connect to server [%s:%u] failed.\n", serverIp, serverPort);
    }
}

void ExcuteListen(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }

    char serverIp[MAX_IP_LENGTH] = {0};
    uint16_t serverPort = 0;
    if (CheckIpport(argv[1], serverIp, &serverPort, 1, SOCKET_TYPE_TCP) != HLC_OK) {
        printf("Invalid [ip:port] format\n");
        return;
    }

    if (g_hlcConfig == NULL) {
        printf("Hlc config is null.\n");
        return;
    }

    if (strncmp(serverIp, g_hlcConfig->ip, MAX_IP_LENGTH) != 0) {
        printf("Request ip not match hlc config ip, ipStr=%s, ipconfig=%s\n", serverIp, g_hlcConfig->ip);
        return;
    }

    RETURN_CODE initFdRc = InitFdStats(0);
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }

    UbrListener* listener = NULL;
    listener = UbrListenerCreate(argv[1], 0);
    if (listener != NULL) {
        int listenFd = AddUbrTrxFdToMap(NULL, listener, g_listenInitFd, 1);
        printf("Listen fd: %d.\n", listenFd);
        if (listener != NULL) {
            printf("addr: %p, name: %s.\n", listener->listenerShm.addr, listener->listenerShm.name);
        }
    } else {
        printf("Create listener failed.\n");
    }
}

void ExcuteAccept(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    int listenFd = 0;
    if (StrToInt(argv[1], &listenFd) != HLC_OK || listenFd < 0 || listenFd >= MAX_FD) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return;
    }
    UbrTrxFdMapData* ubrData = GetUbrDataTrxByFd(listenFd);
    if (ubrData == NULL) {
        printf("Error fd: %d.\n", listenFd);
        return;
    }
    UbrListener* listener = ubrData->listener;
    RETURN_CODE initFdRc = InitFdStats(0);
    if (initFdRc != HLC_OK) {
        printf("Init fdstat 0 failed.\n");
        // 不退出
    }

    UbrTrx *serverTrx = NULL;
    RETURN_CODE rc = HLC_RETRY;
    while ((rc = UbrListenerAccept(listener, 0, &serverTrx, UBR_TRX)) == HLC_RETRY) {};
    if (rc == HLC_OK) {
        PrintfConnectDelay(0, UBR_CONNECT_LATENCY);
        int acceptFd = AddUbrTrxFdToMap(serverTrx, NULL, g_acceptInitFd, 0);
        printf("Accept serverFd=%d success, acceptFd=%d.\n", listenFd, acceptFd);
        if (serverTrx != NULL) {
            printf("Export addr: %p, name: %s.\n", serverTrx->localShm.addr, serverTrx->localShm.name);
            printf("Import addr: %p, name: %s.\n", serverTrx->remoteShm.addr, serverTrx->remoteShm.name);
        }
    } else if (rc == HLC_ERR_TIMEOUT) {
        printf("Accept time out.\n");
    } else if (rc == SHM_ERR_EXIST) {
        printf("Listener accept shm exist.\n");
    } else {
        printf("Listener accept failed.\n");
    }
}

void ExcuteClose(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    if (StrToInt(argv[1], &fd) != HLC_OK || fd < 0 || fd >= MAX_FD) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return;
    }

    UbrTrxFdMapData* ubrData = GetUbrDataTrxByFd(fd);
    if (ubrData == NULL) {
        printf("Error fd: %d.\n", fd);
        return;
    }
    RETURN_CODE rc = HLC_OK;
    if (ubrData->type == 0) {
        UbrTrx* trx = ubrData->ubrTrx;
        uint64_t closeStart = LatencyStart();
        rc = UbrTrxClose(trx);
        LatencyEnd(0, UBR_CLOSE_LATENCY, closeStart);
        PrintfCloseDelay(0, UBR_CLOSE_LATENCY);
        if (rc == HLC_ERR_TIMEOUT) {
            printf("UbrTrx close timeout.\n");
            return;
        } else if (rc != HLC_OK) {
            printf("UbrTrx close failed.\n");
            return;
        }
    } else {
        UbrListener* listener = ubrData->listener;
        rc = UbrListenerDestroy(listener);
        PrintfCloseDelay(0, UBR_CLOSE_LATENCY);
        if (rc != HLC_OK) {
            printf("UbrTrx close failed.\n");
            return;
        }
    }

    if (RemoveUbrTrxFdMap(fd) == 0) {
        printf("Close fd success.\n");
    } else {
        printf("Close fd failed.\n");
    }
}

void ExcuteShutdown(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Usage: shutdown <fd> <how>\n");
        return;
    }

    int fd = 0;
    int how = 0;
    if (StrToInt(argv[1], &fd) != HLC_OK || fd < 0 || fd >= MAX_FD) {
        printf("Invalid argument: \"%s\".\n", argv[1]);
        return;
    }
    if (StrToInt(argv[2], &how) != HLC_OK || how < 0 || how > 2) {
        printf("Invalid argument: \"%s\", valid range [0, 2].\n", argv[2]);
        return;
    }

    UbrTrxFdMapData* ubrData = GetUbrDataTrxByFd(fd);
    if (ubrData == NULL || ubrData->type != 0) {
        printf("Error: fd %d is not a valid Trx fd.\n", fd);
        return;
    }

    UbrTrx* trx = ubrData->ubrTrx;
    RETURN_CODE rc = UbrTrxShutdown(trx, how);
    if (rc == HLC_OK) {
        printf("UbrTrxShutdown fd=%d (how=%d) success.\n", fd, how);
    } else {
        printf("UbrTrxShutdown fd=%d failed, rc=%d.\n", fd, rc);
    }
}

void SendData(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = iops ? SEC_TO_MICROSEC / iops : 0;
    char *sendBuf = (char *)calloc(buflen, sizeof(char));
    if (sendBuf == NULL) {
        printf("Apply send memory failed.\n");
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int sendLen = HLC_RETRY;
    for (uint32_t i = 0; i < times; ++i) {
        for (uint32_t j = 0; j < buflen; ++j) { // 未保留'\0'，方便后续一致性校验
            sendBuf[j] = '0' + ((i * buflen + j) % 10);    // 数据构造采用0-9循环构造(对10取余)
        }
        while ((sendLen = UbrTrxSend(trx, sendBuf, buflen)) == HLC_RETRY) {};
        if (sendLen == HLC_ERR) {
            failFlag = 1;
            break;
        }
        ++cnt;
        (void)usleep(usleepTime);
    }
    FREE_PTR(sendBuf);
    if (failFlag) {
        printf("SendIdx: %d, Send failed.\n", cnt);
    } else {
        printf("Send cnt: %d.\n", cnt);
        printf("Send success.\n");
    }
}

static int RecvDataCheck(uint32_t totalRecvLen, char *recvBuf, uint32_t recvLen)
{
    char ch = '0' + (totalRecvLen % 10);    // 数据构造采用0-9循环构造(对10取余)
    for (uint32_t i = 0; i < recvLen; ++i, ch = '0' + (ch - '0' + 1) % 10) {    // 数据构造采用0-9循环构造(对10取余)
        if (recvBuf[i] != ch) {
            printf("Data check error.\n");
            printf("Error data: send ascii=%d, recv ascii=%d, idx=%d\n", ch, recvBuf[i], i);
            printf("Recv total data:\n");
            printf("%.*s\n", (int)recvLen, recvBuf);
            printf("Recv len: %d\n", recvLen);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void RecvData(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    uint32_t usleepTime = iops ? SEC_TO_MICROSEC / iops : 0;
    char *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        return;
    }
    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    int recvLen = HLC_RETRY;
    uint32_t totalRecvLen = 0;
    for (uint32_t i = 0; i < times; ++i) {
        int ret = memset_s(recvBuf, buflen, 0, buflen);
        if (UNLIKELY(ret != EOK)) {
            printf("Recv buf memset failed.\n");
            failFlag = 1;
            break;
        }
        uint32_t retryCnt = 0;
        while ((recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {
            if (++retryCnt >= UBR_RETRY_MAX_CNT) {
                printf("Recv retry timeout.\n");
                failFlag = 1;
                break;
            }
            (void)usleep(UBR_RETRY_SLEEP_US);
        }
        if (recvLen == HLC_ERR) {
            failFlag = 1;
            break;
        }
        if (g_dataCheckSwitch == DATA_CHECK_ON && RecvDataCheck(totalRecvLen, recvBuf, recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        totalRecvLen += recvLen;
        ++cnt;
        (void)usleep(usleepTime);
    }
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RecvIdx: %d, Recv failed.\n", cnt);
    } else {
        printf("Recv cnt: %d.\n", cnt);
        printf("Recv success.\n");
    }
}

static int RttCInit(char **sendBuf, char **recvBuf, uint32_t buflen)
{
    if (buflen == 0) {
        printf("Rttc buflen must be greater than 0.\n");
        return HLC_ERR;
    }
    *sendBuf = (char *)calloc(buflen, sizeof(char));
    if (*sendBuf == NULL) {
        printf("Apply send memory failed.\n");
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < buflen - 1; ++i) { // 保留'\0'
        (*sendBuf)[i] = '0' + (i % 10);    // 数据构造采用0-9循环构造(对10取余)
    }

    *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (*recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        FREE_PTR(*sendBuf);
        return HLC_ERR;
    }

    RETURN_CODE rc = InitFdStats(0);
    if (rc != HLC_OK) {
        printf("Latency init failed.\n");
        FREE_PTR(*sendBuf);
        FREE_PTR(*recvBuf);
        return rc;
    }
    return HLC_OK;
}

static int DataCheck(char *sendBuf, uint32_t buflen, char *recvBuf, int recvLen)
{
    if (recvLen != buflen) {
        printf("Recv len error.\n");
        return HLC_ERR;
    }
    for (uint32_t i = 0; i < buflen; ++i) {
        if (sendBuf[i] != recvBuf[i]) {
            printf("Data check error.\n");
            printf("Error data: send ascii=%d, recv ascii=%d, idx=%d\n", sendBuf[i], recvBuf[i], i);
            printf("Send total data:\n");
            printf("%.*s\n", (int)buflen, sendBuf);
            printf("Send buffer len: %d\n", buflen);
            printf("Recv total data:\n");
            printf("%.*s\n", recvLen, recvBuf);
            printf("Recv len: %d\n", recvLen);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

static int RttCSendOnce(UbrTrx *trx, const char *sendBuf, uint32_t buflen)
{
    uint64_t sendStart = LatencyStart();
    int sendLen = HLC_RETRY;
    uint32_t retryCnt = 0;
    while ((sendLen = UbrTrxSend(trx, sendBuf, buflen)) == HLC_RETRY) {
        if (++retryCnt >= UBR_RETRY_MAX_CNT) {
            printf("Rttc send retry timeout.\n");
            return HLC_ERR;
        }
        (void)usleep(UBR_RETRY_SLEEP_US);
    }
    if (UNLIKELY(sendLen == HLC_ERR)) {
        return HLC_ERR;
    }
    LatencyEnd(0, SEND_LATENCY, sendStart);
    return HLC_OK;
}

static int RttCRecvOnce(UbrTrx *trx, char *recvBuf, uint32_t buflen, int *recvLen)
{
    int ret = memset_s(recvBuf, buflen, 0, buflen);
    if (UNLIKELY(ret != EOK)) {
        printf("Recv buf memset failed.\n");
        return HLC_ERR;
    }
    uint64_t recvStart = LatencyStart();
    uint32_t retryCnt = 0;
    while ((*recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {
        if (++retryCnt >= UBR_RETRY_MAX_CNT) {
            printf("Rttc recv retry timeout.\n");
            return HLC_ERR;
        }
        (void)usleep(UBR_RETRY_SLEEP_US);
    }
    if (UNLIKELY(*recvLen == HLC_ERR)) {
        return HLC_ERR;
    }
    LatencyEnd(0, RECV_LATENCY, recvStart);
    return HLC_OK;
}

void RttC(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    char *sendBuf = NULL;
    char *recvBuf = NULL;
    if (RttCInit(&sendBuf, &recvBuf, buflen) != HLC_OK) {
        FREE_PTR(sendBuf);
        FREE_PTR(recvBuf);
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < times; ++i) {
        uint64_t sendStart = LatencyStart();
        if (RttCSendOnce(trx, sendBuf, buflen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        int recvLen = 0;
        if (RttCRecvOnce(trx, recvBuf, buflen, &recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        LatencyEnd(0, UBR_RTT_LATENCY, sendStart);

        if (g_dataCheckSwitch == DATA_CHECK_ON && DataCheck(sendBuf, buflen, recvBuf, recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        ++cnt;
    }
    FREE_PTR(sendBuf);
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RttcIdx: %d, Rttc failed.\n", cnt);
    } else {
        printf("Rttc cnt: %d.\n", cnt);
        printf("Rttc success.\n");
    }
}

static int RttSRecvOnce(UbrTrx *trx, char *recvBuf, uint32_t buflen, int *recvLen)
{
    int ret = memset_s(recvBuf, buflen, 0, buflen);
    if (UNLIKELY(ret != EOK)) {
        printf("Recv buf memset failed.\n");
        return HLC_ERR;
    }
    *recvLen = HLC_RETRY;
    uint32_t retryCnt = 0;
    while ((*recvLen = UbrTrxRecv(trx, recvBuf, buflen)) == HLC_RETRY) {
        if (++retryCnt >= UBR_RETRY_MAX_CNT) {
            printf("Rtts recv retry timeout.\n");
            return HLC_ERR;
        }
        (void)usleep(UBR_RETRY_SLEEP_US);
    }
    if (UNLIKELY(*recvLen == HLC_ERR)) {
        printf("Rtts recv failed.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

static int RttSSendOnce(UbrTrx *trx, const char *recvBuf, uint32_t recvLen)
{
    int sendLen = HLC_RETRY;
    uint32_t retryCnt = 0;
    while ((sendLen = UbrTrxSend(trx, recvBuf, recvLen)) == HLC_RETRY) {
        if (++retryCnt >= UBR_RETRY_MAX_CNT) {
            printf("Rtts send retry timeout.\n");
            return HLC_ERR;
        }
        (void)usleep(UBR_RETRY_SLEEP_US);
    }
    if (UNLIKELY(sendLen != (int)recvLen)) {
        printf("Rtts send failed.\n");
        return HLC_ERR;
    }
    return HLC_OK;
}

void RttS(UbrTrx *trx, uint32_t buflen, uint32_t iops, uint32_t times)
{
    char *recvBuf = (char *)calloc(buflen, sizeof(char));
    if (recvBuf == NULL) {
        printf("Apply recv memory failed.\n");
        return;
    }

    uint8_t failFlag = 0;
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < times; ++i) {
        int recvLen = 0;
        if (RttSRecvOnce(trx, recvBuf, buflen, &recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        if (RttSSendOnce(trx, recvBuf, (uint32_t)recvLen) != HLC_OK) {
            failFlag = 1;
            break;
        }
        ++cnt;
    }
    FREE_PTR(recvBuf);
    if (failFlag) {
        printf("RttsIdx: %d, Rtts failed.\n", cnt);
    } else {
        printf("Rtts cnt: %d.\n", cnt);
        printf("Rtts success.\n");
    }
}

typedef struct {
    int fd;
    uint32_t buflen;
    uint32_t iops;
    uint32_t times;
    DATA_OPERATION operation;
} ThreadParam;

void *ExcuteDataExchange(void *p)
{
    ThreadParam *param = (ThreadParam *)p;
    int fd = param->fd;
    uint32_t buflen = param->buflen;
    uint32_t iops = param->iops;
    uint32_t times = param->times;
    DATA_OPERATION operation = param->operation;
    if (operation == SEND || operation == RECV) {
        FREE_PTR(param);
    }
    UbrTrxFdMapData* ubrData = GetUbrDataTrxByFd(fd);
    if (ubrData == NULL) {
        printf("Error fd: %d.\n", fd);
        return NULL;
    }
    UbrTrx *trx = ubrData->ubrTrx;
    if (trx == NULL) {
        printf("Error fd: %d.\n", fd);
        return NULL;
    }
    switch (operation) {
        case SEND:
            SendData(trx, buflen, iops, times);
            break;
        case RECV:
            RecvData(trx, buflen, iops, times);
            break;
        case RTTC:
            RttC(trx, buflen, iops, times);
            break;
        case RTTS:
            RttS(trx, buflen, iops, times);
            break;
        default:
            printf("Invalid operation type.\n");
            break;
    }
    return NULL;
}

void ExcuteSend(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    uint32_t buflen = 0;
    uint32_t iops = 0;
    uint32_t times = 0;
    if (ParseUbrDataParam(argv, &fd, &buflen, &iops, &times) != HLC_OK) {
        return;
    }

    pthread_t tid;
    ThreadParam *p = (ThreadParam *)malloc(sizeof(ThreadParam));
    if (p == NULL) {
        printf("Malloc send param failed.\n");
        return;
    }
    p->fd = fd;
    p->buflen = buflen;
    p->iops = iops;
    p->times = times;
    p->operation = SEND;
    int ret = pthread_create(&tid, NULL, ExcuteDataExchange, p);
    if (ret != 0) {
        printf("Create send thread failed.\n");
        FREE_PTR(p);
        return;
    }
    (void)pthread_detach(tid);
}

void ExcuteRecv(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    uint32_t buflen = 0;
    uint32_t iops = 0;
    uint32_t times = 0;
    if (ParseUbrDataParam(argv, &fd, &buflen, &iops, &times) != HLC_OK) {
        return;
    }

    pthread_t tid;
    ThreadParam *p = (ThreadParam *)malloc(sizeof(ThreadParam));
    if (p == NULL) {
        printf("Malloc recv param failed.\n");
        return;
    }
    p->fd = fd;
    p->buflen = buflen;
    p->iops = iops;
    p->times = times;
    p->operation = RECV;
    int ret = pthread_create(&tid, NULL, ExcuteDataExchange, p);
    if (ret != 0) {
        printf("Create recv thread failed.\n");
        FREE_PTR(p);
        return;
    }
    (void)pthread_detach(tid);
}

void ExcuteRttc(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    uint32_t buflen = 0;
    uint32_t iops = 0;
    uint32_t times = 0;
    if (ParseUbrDataParam(argv, &fd, &buflen, &iops, &times) != HLC_OK) {
        return;
    }

    ThreadParam p = {.fd = fd, .buflen = buflen, .iops = iops, .times = times, .operation = RTTC};
    ExcuteDataExchange(&p);
}

void ExcuteRtts(int argc, char *argv[])
{
    if (argc != ARGS_NUM_5) {
        printf("Invalid arg num.\n");
        return;
    }
    int fd = 0;
    uint32_t buflen = 0;
    uint32_t iops = 0;
    uint32_t times = 0;
    if (ParseUbrDataParam(argv, &fd, &buflen, &iops, &times) != HLC_OK) {
        return;
    }

    ThreadParam p = {.fd = fd, .buflen = buflen, .iops = iops, .times = times, .operation = RTTS};
    ExcuteDataExchange(&p);
}

void ExcuteTimeout(int argc, char *argv[])
{
    if (argc != ARGS_NUM_3) {
        printf("Invalid arg num.\n");
        return;
    }
    int ret = 0;
    int timeout = 0;
    int timeoutType = 0;
    if (StrToInt(argv[1], &timeoutType) != HLC_OK || timeoutType < 0 ||
        StrToInt(argv[ARGS_NUM_2], &timeout) != HLC_OK || timeout < 0) {
        printf("Invalid input\n");
        return;
    }
    ret = UbrSetTimeout(timeoutType, timeout);
    if (ret != HLC_OK) {
        printf("Set timeout failed.\n");
        return;
    }
    printf("Set timeout success, timeout=%d.\n", timeout);
}

void PrintHelp(void)
{
    printf("Command List: ubr tcp udp\n");
}

void PrintCmdHelp(Command *cmd)
{
    if (cmd == NULL || cmd->name == NULL) {
        return;
    }

    printf("%s     %s\n", cmd->name, cmd->help);
}

void ExcuteHelp(int argc, char *argv[])
{
    printf("[Command]  [Description]\n");
    for (Command *cmd = g_commands; cmd != NULL && cmd->name != NULL; cmd++) {
        PrintCmdHelp(cmd);
    }
    for (Command *cmd = g_commonCmds; cmd != NULL && cmd->name != NULL; cmd++) {
        PrintCmdHelp(cmd);
    }
}

int ParseInput(char *input)
{
    if (input == NULL || strlen(input) == 0) {
        return HLC_OK;
    }
    // 移除行尾换行符
    input[strcspn(input, "\n")] = '\0';
    // 跳过前导空白
    while (isspace(*input)) {
        input++;
    }
    if (*input == '\0') {
        return HLC_OK;
    }
    char *args[MAX_ARGS] = {0};
    int argc = 0;
    // 分割命令行参数
    char *token = strtok(input, " ");
    while (token != NULL && argc < MAX_ARGS - 1) {
        args[argc++] = token;
        token = strtok(NULL, " ");
    }

    // 查找并执行命令
    for (Command *cmd = g_commands; cmd != NULL && cmd->name != NULL; cmd++) {
        if (args[0] != NULL && strcmp(args[0], cmd->name) == 0) {
            if (cmd->func == NULL) {
                return HLC_ERR;
            }
            cmd->func(argc, args);
            return HLC_OK;
        }
    }

    for (Command *cmd = g_commonCmds; cmd != NULL && cmd->name != NULL; cmd++) {
        if (args[0] != NULL && strcmp(args[0], cmd->name) == 0) {
            if (cmd->func == NULL) {
                return HLC_ERR;
            }
            cmd->func(argc, args);
            return HLC_OK;
        }
    }
    printf("Command not found, input 'help' for more infomation\n");
    return HLC_OK;
}

/* MUXER_READ 下只应把 muxer 的收包命令交给对应处理器；其它输入（exit/help/close 等）
 * 必须按普通命令处理，否则一个残留的就绪事件会把下一条命令吞掉（如 exit 被当作 recv 解析）。 */
static int IsMuxerRecvCommand(const char *input)
{
    char cmd[PARAM_MAX_LENGTH] = {0};
    if (input == NULL || sscanf_s(input, "%s", cmd, sizeof(cmd)) != 1) {
        return 0;
    }
    return strcmp(cmd, "recv") == 0 || strcmp(cmd, "recvfrom") == 0;
}

void EnterCli(char *title)
{
    char *input = NULL;
    while (1) {
        input = readline(title);
        if (!input) {
            printf("hlcperf exit.\n");
            break;
        }
        if (strlen(input) > 0) {
            add_history(input);
        }
        if (atomic_load(&g_readlineType) == MAIN_READ) {
            int ret = ParseInput(input);
            if (ret != HLC_OK) {
                break;
            }
        } else if (atomic_load(&g_readlineType) == MUXER_READ) {
            if (strlen(input) == 0) {
                printf("Please enter the command: tcp use recv, udp use recvfrom\n");
                continue;
            }
            atomic_store(&g_readlineType, MAIN_READ);
            int ret = HLC_OK;
            if (IsMuxerRecvCommand(input) && strcmp(title, "tcp>") == 0) {
                TcpCommFdProcess(input);
            } else if (IsMuxerRecvCommand(input) && strcmp(title, "udp>") == 0) {
                UdpCommFdProcess(input);
            } else {
                ret = ParseInput(input);
            }
            if (ret != HLC_OK) {
                break;
            }
        }
        free(input);
    }
}

void AttachUbrCommand(Command **out)
{
    if (out != NULL) {
        *out = g_ubrCommands;
    }
}

int ParseArgument(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        return HLC_ERR;
    }
    atomic_init(&g_readlineType, 0);
    if (!strcmp(argv[1], "ubr")) {
        AttachUbrCommand(&g_commands);
        EnterCli("ubr>");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "tcp")) {
        AttachTcpCommand(&g_commands);
        EnterCli("tcp>");
        return HLC_OK;
    }
    if (!strcmp(argv[1], "udp")) {
        AttachUdpCommand(&g_commands);
        EnterCli("udp>");
        return HLC_OK;
    }
    return HLC_ERR;
}


RETURN_CODE DataCheckWithFd(int fd, uint8_t *sntf, ssize_t sntlen, uint8_t *rcvf, ssize_t rcvlen)
{
    if (UNLIKELY((sntf == NULL) || (rcvf == NULL) || (sntlen < 0) || (rcvlen < 0))) {
        return HLC_ERR;
    }
    for (ssize_t i = 0; i < sntlen && i < rcvlen; i++) {
        if (sntf[i] != rcvf[i]) { /* 比较发送&接收数据是否一致 */
            printf("[fd=%d]Data check error.\n", fd);
            printf("[fd=%d]Error data: send uint8_t=%u, recv uint8_t=%u, idx=%zd.\n", fd, sntf[i], rcvf[i], i);
            printf("[fd=%d]Send buffer len: %zd\n", fd, sntlen);
            printf("[fd=%d]Recv buffer len: %zd\n", fd, rcvlen);
            return HLC_ERR;
        }
    }
    return HLC_OK;
}

void ExcuteGetShmAddr(int argc, char *argv[])
{
    if (argc != ARGS_NUM_2) {
        printf("Invalid arg num.\n");
        return;
    }
    RETURN_CODE ret = HLC_OK ;
    SHM shm = {0};
    if (strcpy_s(shm.name, SHM_MAX_NAME_BUFF_LEN, argv[1])) {
        printf("Copy shm name failed.\n");
        return;
    }
    shm.len = SHM_ALLOC_SIZE;
    ret = ShmRemoteMalloc(&shm);
    if (ret != HLC_OK) {
        printf("Get shm addr failed. ret = %u\n", ret);
        return;
    }
    printf("Import addr: %p, name: %s.\n", shm.addr, shm.name);
}

static void *TokenBucketWorker(void *args);
// 创建令牌桶填充线程，并按配置设置 CPU 亲和性
static RETURN_CODE TokenBucketStartWorker(TokenBucket *tb, ArrayConfig *coreArrayConfig)
{
    int ret = pthread_attr_init(&tb->attr); // 初始化默认线程属性
    if (ret != 0) {
        return HLC_ERR;
    }
    uint32_t *cores = coreArrayConfig->arrayList.intArray;
    uint32_t coreNum = coreArrayConfig->arraySize;
    if (cores != NULL && coreNum != 0) { // 按需设置CPU亲和性
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);

        for (uint32_t i = 0; i < coreNum; i++) {
            uint32_t core = cores[i];
            if (core >= CPU_SETSIZE) {
                printf("Invalid cpu core %u, out of range [0, %d), ignored.\n", core, CPU_SETSIZE);
                continue;
            }
            CPU_SET(core, &cpuset);
        }

        ret = pthread_attr_setaffinity_np(&tb->attr, sizeof(cpu_set_t), &cpuset);
        if (ret != 0) {
            (void)pthread_attr_destroy(&tb->attr);
            return HLC_ERR;
        }
    }

    ret = pthread_create(&tb->tid, &tb->attr, TokenBucketWorker, (void *)tb);
    (void)pthread_attr_destroy(&tb->attr);
    return ret == 0 ? HLC_OK : HLC_ERR;
}

// 初始化令牌桶，需要tb指针等有效且失败后内部会清理资源
RETURN_CODE TokenBucketInit(TokenBucket *tb, int capacity, ArrayConfig *coreArrayConfig)
{
    if (tb == NULL) {
        return HLC_ERR;
    }
    if (capacity > TOKEN_BUCKET_CAPACITY_MAX) {
        printf("iops too large, limit is %d.\n", TOKEN_BUCKET_CAPACITY_MAX);
        return HLC_ERR;
    }

    tb->capacity = capacity;
    tb->isRunning = true;
    ATOMIC_INIT(tb->tokens, capacity); // 初始是填满的
    if (capacity <= 0) {
        // 不创建线程
        return HLC_OK;
    }

    tb->fillInterval = TOKEN_BUCKET_FILL_INTERVAL_THRESHOLD;
    uint64_t intervalAddN64 = ((uint64_t)capacity * tb->fillInterval) / SEC_TO_MICROSEC;
    if (intervalAddN64 > (uint64_t)INT32_MAX) {
        printf("iops too large, intervalAddN overflow.\n");
        return HLC_ERR;
    }
    tb->intervalAddN = (int)intervalAddN64;
    if (tb->intervalAddN == 0) {
        tb->intervalAddN = 1;
        tb->fillInterval = (SEC_TO_MICROSEC * tb->intervalAddN) / capacity;
    }

    return TokenBucketStartWorker(tb, coreArrayConfig);
}

// 需要确保tb指针有效、令牌桶合法！！！
void TokenBucketDestroy(TokenBucket *tb)
{
    if (tb == NULL) {
        return;
    }

    tb->isRunning = false; // 停止令牌桶
    if (tb->capacity == 0) {
        return; // 线程不需要清理
    }

    (void)pthread_join(tb->tid, NULL);
}

// 生产令牌，仅capacity大于0时生效
static void *TokenBucketWorker(void *args)
{
    TokenBucket *tb = (TokenBucket *)args;
    int capacity = tb->capacity;
    uint64_t fillInterval = tb->fillInterval;
    int intervalAddN = tb->intervalAddN;

    while (tb->isRunning == true) {
        int current = ATOMIC_LOAD(tb->tokens);
        if (current < capacity) {
            int toAdd = intervalAddN;
            int available = capacity - current;
            if (toAdd > available) {
                toAdd = available;
            }

            if (toAdd > 0) {
                ATOMIC_ADD(tb->tokens, toAdd);
            }
        }
        if (fillInterval > 0) {
            (void)usleep(fillInterval);
        }
    }

    return NULL;
}

// 消费令牌
void TokenBucketGetToken(TokenBucket *tb)
{
    if (tb == NULL || tb->capacity <= 0) {
        return;
    }

    while (ATOMIC_LOAD(tb->tokens) <= 0) {
    }
    ATOMIC_SUB(tb->tokens, 1);
}