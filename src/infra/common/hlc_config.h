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

#ifndef HLC_CONFIG_H
#define HLC_CONFIG_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <numa.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include "validation_utils.h"
#include "common.h"
#include "log.h"
#include "cJSON.h"
#include "shm_def.h"
#include "socket_def.h"
#include "ubs_mem_def.h"

/* 默认配置文件路径（编译期）；运行时可被环境变量 HLC_CONFIG_PATH 覆盖，见 HlcConfigInit()。
 * 覆盖路径不可读时继续按启动失败处理，不静默回退本默认值。 */
#ifdef UT
#define HLC_CONFIG_PATH ROOT_PATH "/config.json"
#else
#define HLC_CONFIG_PATH "/opt/hlc/conf/hlc_config.json"
#endif

#define NO_LIMIT 0
#define STAT_UP 1
#define STAT_OFF 0
#define STAT_MIN_CYCLE 1
#define STAT_MAX_CYCLE 300
#define MIN_PORT 1025
#define MAX_PORT 65535
#define MIN_TIMEOUT (-1)
#define MAX_TIMEOUT INT_MAX
#define DATA_QUEUE_MIN_SIZE 4
#define DATA_QUEUE_MAX_SIZE 128
#define UPDATE_TAIL_MIN_PRO 1
#define UPDATE_TAIL_MAX_PRO 1024
#define TIMER_MIN_INTERVAL 1
#define TIMER_MAX_INTERVAL 1000
#define IO_MIN_TIMEOUT 1
#define IO_MAX_TIMEOUT 30
#define CONNECT_MIN_TIMEOUT 10
#define DISCONNECT_MIN_TIMEOUT 1
#define LINK_MAX_TIMEOUT 30
#define MIN_SOCKET_NUM 1
#define MAX_SOCKET_NUM 1024
#define SERVER_PORT_MIN_CONNECT_NUM 1
#define SERVER_PORT_MAX_CONNECT_NUM 16
#define MIN_LATENCY_STAT_NUM_CONFIG 1
#define MAX_LATENCY_STAT_NUM_CONFIG 1048576
#define CPU_CORE_MAX INT32_MAX
#define ALL_NODE_NUM 16
#define UNDEFINE_NUM 0
#define SHM_WR_DELAY_COMP_ON 1
#define SHM_WR_DELAY_COMP_OFF 0
#define UBR_CLEAR_RESOURCE_MAX_SEC 3600
#define UBR_CLEAR_RESOURCE_MIN_SEC 1
#define HEARTBEAT_INTERVAL_MIN 1
#define HEARTBEAT_INTERVAL_MAX 100
#define HEARTBEAT_RETRY_MIN 3
#define HEARTBEAT_RETRY_MAX 10
#define MPA_MUXER_SPIN_USERC_MIN 1
#define MPA_MUXER_SPIN_USERC_MAX INT32_MAX
#define MPA_MUXER_MAX_USLEEP_MIN 0
#define MPA_MUXER_MAX_USLEEP_MAX INT32_MAX
#define IPADDR_NEED_TO_FILL 4
#define MIN_NIC_TYPE 0
#define MAX_NIC_TYPE 3
#define MAX_FILE_PATH_LEN 256
#define NIC_TYPE_DEFAULT 0
#define NIC_TYPE_YUS 2
#define NUMA_ID_MAX 3
#define DUMP_PATH_DEFAULT "/opt/hlc/dump"
#define DUMP_FLUSH_INTERVAL_DEFAULT_US 1000
#define DUMP_MAX_FILE_BYTES_DEFAULT ((uint32_t)1 << 30)
#define DUMP_MAX_FILE_MIN_BYTES (1 * 1024 * 1024)
#define PORTS_PER_BYTE_SHIFT 3
#define PORTS_PER_BYTE_MASK 7
#ifdef __cplusplus
extern "C"
{
#endif

typedef struct {
    char ip[IP_MAX_SIZE];
    struct in_addr addr;
} IpAddr;

typedef struct {
    uint32_t minPort;
    uint32_t maxPort;
} PortRange;

typedef struct TagArrayConfig {
    union {
        uint32_t *intArray;
        PortRange *portArray;
        IpAddr *ipArray;
    } arrayList;
    uint32_t arraySize;
} ArrayConfig;

typedef struct {
    ArrayConfig ipList;
    uint32_t listSwitch;
} IpList;

typedef enum TagProtocolType {
    HLC_IPV4_NONE = 0,
    HLC_IPV4_TCP = 0x01,
    HLC_IPV4_UDP = 0x02,
    HLC_IPV4_UDP_TCP = 0x03,
} ProtocolType;

typedef struct TagHlcConfig {
    uint32_t maxSystemFd;          // 系统最大fd
    uint32_t nodeLocation;          // 节点在集群中的位置
    uint32_t latencyStatNum;        // 每条任务统计的时延最大数

    ArrayConfig timerCpuCores;      // Timer模块绑核核心
    ArrayConfig nonblockConnectCores;         // 非阻塞建链绑核位置

    uint32_t hlcLogLevel;
    uint32_t statPrintfSwitch;      // 统计信息打印开关;
    uint32_t statPrintfCycle;       // 统计信息打印周期;
    int bindNuma;                  // 设置numa亲和
    ProtocolType hlcProtocol;              // 加速协议类型
    ArrayConfig hlcTcpPort;
    ArrayConfig hlcUdpPort;
    PortRange randomPort;
    ArrayConfig reusePorts;            // 复用端口
    uint32_t reuseTimes;               // 复用端口次数
    ArrayConfig blackListPorts;        // 端口黑名单
    uint32_t muxerSpinUsec;
    uint32_t muxerMaxUsleep;
    uint32_t dataQueueSize;
    uint32_t updateTailReadData;    // 更新tail读取数据个数
    uint32_t flyingIoTimeOut;
    uint32_t eventQTimerInterval;
    uint32_t connectTimeout;
    uint32_t disconnectTimeout;
    uint32_t ubrMaxManagedNum;
    uint32_t ubrMaxListenerNum;
    uint32_t shmType; // shm类型 0: ub(已废弃,不可配置), 1:ipc, 2:ubs
    uint32_t shmWrDelayComp; // 是否开启写接力，默认开启
    uint32_t hbTimerIntervalSec;
    uint32_t hbRetryCnt;
    char ip[IP_MAX_SIZE];
    char hostname[MAX_HOST_NAME_DESC_LENGTH];
    IpList whiteList;
    IpList blackList;
    IpAddr minRemoteIp;
    IpAddr maxRemoteIp;
    IpAddr minMulticastIp;
    IpAddr maxMulticastIp;
    ssize_t udpRemoteIpRangeSize;
    ssize_t udpMulticastIpRangeSize;
    uint32_t nicType;
    char yusLibPath[MAX_FILE_PATH_LEN];
    uint32_t multiBlockModeThreshold; // 通过UbrTrxSendMultiBlock发送数据大小阈值

    // dump 诊断落盘配置（hlc_dump_design V1.1，仅 5 个有效项；dumpConfigValid 标记解析结果）
    uint32_t dumpEnable;                 // dump_enable: 0/1
    char dumpPath[MAX_FILE_PATH_LEN];    // dump_path: 输出目录
    uint32_t dumpFlushIntervalUs;        // dump_flush_interval_us: Timer 检查周期
    uint32_t dumpMaxFileBytes;           // dump_max_file_bytes: 单文件滚动阈值
    ArrayConfig dumpCpuCores;            // dump_cpu_cores: 落盘线程绑核
    int dumpConfigValid;                 // dump 配置是否合法（0=非法，1=合法），非法时保持诊断关闭
    uint8_t *tcpPortBitmap;          // TCP端口劫持范围bitmap
    uint8_t *udpPortBitmap;          // UDP端口劫持范围bitmap
 
    uint32_t udpTotalPorts;             // udp端口劫持总数
    uint32_t *udpPortMapping;           // udp端口映射表：实际端口 -> 索引偏移
    uint16_t *udpPortRevMapping;        // udp反向映射表：索引偏移 -> 真实端口
} HlcConfig;

typedef enum TagHlcConfigType {
    HLC_CONFIG_TYPE_UINT32,
    HLC_CONFIG_TYPE_INT,
    HLC_CONFIG_TYPE_STRING,
    HLC_CONFIG_TYPE_INT_ARRAY,
    HLC_CONFIG_TYPE_STRING_ARRAY,
    HLC_CONFIG_TYPE_INT_GRID,
    HLC_CONFIG_TYPE_PORT_RANGE
} HlcConfigType;

typedef RETURN_CODE (*ConfigValidator)(const char *key, const void *value, const int minValue, const int maxValue);

typedef struct TagConfigItem {
    const char *key;    // 配置项名称
    const char *parentKey; // 当前配置项属于哪个子对象
    HlcConfigType type; // 配置项类型
    void *configValue;  // 配置项值在HlcConfig结构体中的地址
    int minValue;    // 配置项最小值，针对数值型配置项
    int maxValue;    // 配置项最大值，针对数值型配置项
    size_t maxSize;  // 配置项最大长度，针对字符串配置项
    ConfigValidator validator;  // 配置项验证函数，用于验证配置项是否合法
} ConfigItem;

extern HlcConfig* g_hlcConfig;

static inline bool IsPortInRange(uint32_t port, const uint8_t *bitmap)
{
    if (UNLIKELY(g_hlcConfig == NULL || bitmap == NULL)) {
        return false;
    }
    return (bitmap[port >> PORTS_PER_BYTE_SHIFT] & (1 << (port & PORTS_PER_BYTE_MASK))) != 0;
}
 
static inline bool IsPortIntercepted(uint32_t port, SOCKET_TYPE type)
{
    if (port == 0) { // 默认劫持随机端口
        return true;
    }
 
    if (UNLIKELY(port < MIN_PORT || port > MAX_PORT)) {
        return false;
    }
 
    if (type == SOCKET_TYPE_UDP) {
        return IsPortInRange(port, g_hlcConfig->udpPortBitmap);
    }
    return IsPortInRange(port, g_hlcConfig->tcpPortBitmap);
}
 
static inline uint32_t GetPortOffset(uint32_t realPort)
{
    if (realPort > MAX_PORT || g_hlcConfig == NULL || g_hlcConfig->udpPortMapping == NULL ||
        g_hlcConfig->udpPortMapping[realPort] >= MAX_PORT) {
        return 0;
    }
    return g_hlcConfig->udpPortMapping[realPort];
}
 
static inline uint16_t GetRealPortFromIndex(uint32_t portIndex)
{
    if (g_hlcConfig == NULL || g_hlcConfig->udpPortRevMapping == NULL ||
        portIndex >= g_hlcConfig->udpTotalPorts) {
        return 0;
    }
    return g_hlcConfig->udpPortRevMapping[portIndex];
}

/**
 * @brief 配置文件初始化
 * @details 用于解析配置文件，配置文件为JSON格式
 */
RETURN_CODE HlcConfigInit(void);

/**
 * @brief 获取配置项
 * @param 无
* @return 返回配置项JSON对象
 */
RETURN_CODE HlcConfigLoad(const char *hlcConfigPath, cJSON **json);

/**
 * @brief 初始化全局配置项
 * @param 无
 * @return 返回配置项结构体
 */
RETURN_CODE HlcConfigParse(cJSON **json);

/**
 * @brief 主动释放申请的资源
 * @details
 */
void HlcConfigFini(void);


#ifdef UT
STATIC RETURN_CODE ProcessConfigItem(ConfigItem *item, cJSON **json);
#endif

#ifdef __cplusplus
}
#endif
#endif // HLC_CONFIG_H