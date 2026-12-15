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
#include "dtfuzz_common.h"

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_CONFIG_LOAD_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_config_load";
    FILE *cfg = fopen("/tmp/hlc_cfg_valid.json", "w");
    if (cfg != NULL) {
        (void)fputs("{\"infra\":{\"node_location\":1}}", cfg);
        (void)fclose(cfg);
    }
    cfg = fopen("/tmp/hlc_cfg_bad.json", "w");
    if (cfg != NULL) {
        (void)fputs("{not a json", cfg);
        (void)fclose(cfg);
    }
    cfg = fopen("/tmp/hlc_cfg_empty.json", "w");
    if (cfg != NULL) {
        (void)fclose(cfg);
    }
    DT_FUZZ_START(0, FUZZ_TIMES_CONFIG, corpusPath, 0)
    {
        const char *path = NULL;
        switch (FuzzInt(0, 0, 0, 3, "case")) {
            case 0:
                path = "/tmp/hlc_cfg_valid.json";
                break;
            case 1:
                path = "/tmp/hlc_cfg_bad.json";
                break;
            case 2:
                path = "/tmp/hlc_cfg_empty.json";
                break;
            default:
                path = "/tmp/hlc_cfg_not_exist.json";
                break;
        }
        cJSON *json = NULL;
        if (HlcConfigLoad(path, &json) == HLC_OK && json != NULL) {
            cJSON_Delete(json);
        }
    }
    DT_FUZZ_END()
}

/* ---------------- epoll 链表原语 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_DUMP_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_dump";
    /* 备份并临时打开 dump 配置，跑完恢复，避免影响其它用例 */
    uint32_t oldEnable = g_hlcConfig->dumpEnable;
    int oldValid = g_hlcConfig->dumpConfigValid;
    uint32_t oldFlush = g_hlcConfig->dumpFlushIntervalUs;
    uint32_t oldMaxBytes = g_hlcConfig->dumpMaxFileBytes;
    char oldPath[MAX_FILE_PATH_LEN];
    (void)snprintf(oldPath, sizeof(oldPath), "%s", g_hlcConfig->dumpPath);

    (void)mkdir("/tmp/hlc_dump_ut", 0750);
    (void)snprintf(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath), "%s", "/tmp/hlc_dump_ut");
    g_hlcConfig->dumpEnable = 1;
    g_hlcConfig->dumpConfigValid = 1;
    if (g_hlcConfig->dumpFlushIntervalUs == 0) {
        g_hlcConfig->dumpFlushIntervalUs = 1000;
    }
    if (g_hlcConfig->dumpMaxFileBytes < DUMP_MAX_FILE_MIN_BYTES) {
        g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_MIN_BYTES;
    }

    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        (void)DumpInit();
        DumpPktMeta meta;
        (void)memset(&meta, 0, sizeof(meta));
        meta.protocol = FuzzBool(0, "isTcp") ? DUMP_PROTO_TCP : DUMP_PROTO_UDP;
        meta.srcIp = htonl((uint32_t)FuzzInt(1, 0x7F000001, 0, 0x7FFFFFFF, "srcIp"));
        meta.dstIp = htonl((uint32_t)FuzzInt(2, 0x7F000001, 0, 0x7FFFFFFF, "dstIp"));
        meta.srcPort = htons((uint16_t)FuzzInt(3, 50000, 0, 65535, "srcPort"));
        meta.dstPort = htons((uint16_t)FuzzInt(4, 50000, 0, 65535, "dstPort"));
        char data[256] = {0};
        size_t len = (size_t)FuzzInt(5, 32, 0, (int)sizeof(data), "len");
        int dir = FuzzInt(6, DUMP_DIRECTION_TX, 0, DUMP_DIRECTION_NUM, "dir");
        (void)DumpPut((DumpDirection)dir, &meta, data, len);
        (void)DumpPut((DumpDirection)dir, NULL, data, len);
        (void)DumpPut((DumpDirection)dir, &meta, NULL, len);
        DumpStop();
    }
    DT_FUZZ_END()

    g_hlcConfig->dumpEnable = oldEnable;
    g_hlcConfig->dumpConfigValid = oldValid;
    g_hlcConfig->dumpFlushIntervalUs = oldFlush;
    g_hlcConfig->dumpMaxFileBytes = oldMaxBytes;
    (void)snprintf(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath), "%s", oldPath);
}

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_DUMP_FLUSH_DTFUZZ) {
    uint32_t oldEnable = g_hlcConfig->dumpEnable;
    int oldValid = g_hlcConfig->dumpConfigValid;
    uint32_t oldFlush = g_hlcConfig->dumpFlushIntervalUs;
    char oldPath[MAX_FILE_PATH_LEN];
    (void)snprintf(oldPath, sizeof(oldPath), "%s", g_hlcConfig->dumpPath);
    /* 临时给落盘线程配置一个绑核，覆盖 InitDumpCpuSet */
    ArrayConfig oldCores = g_hlcConfig->dumpCpuCores;
    uint32_t dumpCore = 0;
    g_hlcConfig->dumpCpuCores.arrayList.intArray = &dumpCore;
    g_hlcConfig->dumpCpuCores.arraySize = 1;

    (void)mkdir("/tmp/hlc_dump_flush", 0750);
    (void)snprintf(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath), "%s", "/tmp/hlc_dump_flush");
    g_hlcConfig->dumpEnable = 1;
    g_hlcConfig->dumpConfigValid = 1;
    g_hlcConfig->dumpFlushIntervalUs = 1000;

    if (DumpInit() == DUMP_OK) {
        DumpPktMeta meta;
        (void)memset(&meta, 0, sizeof(meta));
        meta.protocol = DUMP_PROTO_UDP;
        meta.srcIp = htonl(0x7F000001);
        meta.dstIp = htonl(0x7F000002);
        meta.srcPort = htons(50000);
        meta.dstPort = htons(50001);
        char data[128] = {0};
        for (int i = 0; i < 8; i++) {
            (void)DumpPut(DUMP_DIRECTION_TX, &meta, data, sizeof(data));
            (void)DumpPut(DUMP_DIRECTION_RX, &meta, data, sizeof(data));
        }
        /* 等待 flush 定时器至少触发一次 */
        (void)usleep(5000);
        DumpStop();
    }
    /* dump 已关闭时的 fork 钩子走早退分支 */
    DumpNotifyForkChild();
    DumpReinitAfterFork();

    g_hlcConfig->dumpEnable = oldEnable;
    g_hlcConfig->dumpConfigValid = oldValid;
    g_hlcConfig->dumpFlushIntervalUs = oldFlush;
    g_hlcConfig->dumpCpuCores = oldCores;
    (void)snprintf(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath), "%s", oldPath);
}

/* ---------------- 配置加载：文件读取/解析路径 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_IP_UTILS_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_ip_utils";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        char ipStr[64];
        (void)snprintf(ipStr, sizeof(ipStr), "%d.%d.%d.%d:%d",
            FuzzInt(0, 127, 0, 300, "a"), FuzzInt(1, 0, 0, 300, "b"),
            FuzzInt(2, 0, 0, 300, "c"), FuzzInt(3, 1, 0, 300, "d"),
            FuzzInt(4, 50000, -1, 70000, "port"));
        struct sockaddr_storage addrStorage;
        (void)memset(&addrStorage, 0, sizeof(addrStorage));
        struct sockaddr *addr = (struct sockaddr *)&addrStorage;
        (void)IpPortStr2SockAddr(ipStr, addr);
        char out[128] = {0};
        SockAddr2IpStr(addr, out, sizeof(out));
        SockAddr2IpHexStr(addr, out, sizeof(out));
        (void)IpHexStr2SockAddr(ipStr, addr);
        (void)SockAddrCmp(addr, addr);
        (void)IsMulticastAddr(addr);
        (void)IsMulticastAddrStr(ipStr);
        (void)Ipv4AddrStrRangeSize(ipStr, ipStr);
        (void)IsValidUdpRemoteMulticastSAddr(addrStorage.ss_family);
        (void)IsInList(addr, (LIST_TYPE)FuzzInt(5, 0, 0, 4, "listType"));
    }
    DT_FUZZ_END()
}

/* ---------------- 定时器模块 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_LATENCY_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_latency";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        int fd = FuzzInt(0, 3, 0, 64, "fd");
        int type = FuzzInt(1, 0, 0, LATENCY_TASK_TYPE_NUM - 1, "type");
        if (InitFdStats(fd) != HLC_OK) {
            continue;
        }
        LatencyEnd((uint32_t)fd, (LatencyTaskType)type, 0);
        LatencyStatSlot *slots = g_latencyStats[fd].tasks[type].slots;
        /* 各 type 的 slot 容量不同（部分为 1），cap 不能超过实际容量 */
        uint32_t realCap = g_latencyStats[fd].tasks[type].capacity;
        uint32_t cap = (uint32_t)FuzzInt(2, (int)realCap, 0, (int)realCap, "cap");
        LatencyPercentileData data;
        (void)LatencyFetchByPercentile(slots, cap, &data);
        (void)LatencyFetchAvg(slots, cap);
        (void)LatencyPeek(&slots[0]);
        (void)LatencyPeekByType((uint32_t)type, (uint32_t)fd);
        uint32_t size = 0;
        LatencyStatSlot *full = LatencyPopFullData((LatencyTaskType)type, (uint32_t)fd, &size);
        free(full);
        (void)EnlargeFdStats((uint32_t)fd, (LatencyTaskType)type,
            (uint32_t)FuzzInt(3, 16, 0, 2048, "size"));
        (void)DestroyFdStats(fd);
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_SHM_DEPRECATED_UB_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_shm_deprecated_ub";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        SHM shm;
        (void)memset(&shm, 0, sizeof(shm));
        (void)snprintf(shm.name, sizeof(shm.name), "HLC_FUZZ_UB_%d", FuzzInt(0, 1, 0, 8, "nameIdx"));
        shm.len = (size_t)FuzzInt(1, 64, 0, 4096, "len");
        uint8_t fake[64] = {0};
        shm.addr = FuzzBool(2, "hasAddr") ? fake : NULL;
        int prot = FuzzInt(3, PROT_READ | PROT_WRITE, 0, 0xFF, "prot");
        /* RackMem(UB) 后端已废弃：分发表层应统一返回错误，不得走其他后端的实现 */
        SetShmType(SHM_TYPE_UB);
        (void)ShmLocalMalloc(&shm);
        (void)ShmLocalMmap(&shm, prot);
        (void)ShmMunmap(&shm);
        (void)ShmFree(&shm);
        (void)ShmLocalFree(&shm);
        (void)ShmRemoteFree(&shm);
        /* 分发表层：覆盖 IPC/UBS/非法类型三条健在分支 */
        SetShmType(SHM_TYPE_IPC);
        (void)ShmLocalMmap(&shm, prot);
        SetShmType(SHM_TYPE_UBS);
        (void)ShmLocalMmap(&shm, prot);
        SetShmType(SHM_TYPE_UNSUPPORT);
        (void)ShmLocalMmap(&shm, prot);
        SetShmType(SHM_TYPE_IPC);
    }
    DT_FUZZ_END()

    /* 分发表层六类操作 × 四种 shm 类型（含已废弃的 UB：应返回 SHM_ERR 而非崩溃） */
    for (int t = 0; t <= (int)SHM_TYPE_UNSUPPORT; t++) {
        SHM s;
        (void)memset(&s, 0, sizeof(s));
        (void)snprintf(s.name, sizeof(s.name), "HLC_FUZZ_DISP_%d", t);
        s.len = 64;
        SetShmType((SHM_TYPE)t);
        (void)ShmLocalMalloc(&s);
        (void)ShmLocalCalloc(&s);
        (void)ShmLocalMmap(&s, PROT_READ | PROT_WRITE);
        (void)ShmRemoteMalloc(&s);
        (void)ShmMunmap(&s);
        (void)ShmLocalFree(&s);
        (void)ShmRemoteFree(&s);
        (void)ShmFree(&s);
    }
    SetShmType(SHM_TYPE_IPC);
}

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_SHM_UBS_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_shm_ubs";
    /* UbsShmInit 会 dlopen libubse-client（RTLD_DEEPBIND 与 ASAN 不兼容），
     * 这里直接走惰性初始化守卫，覆盖 UBS 共享内存的映射/释放路径。
     * 惰性初始化内部会创建 shm 清理定时器，需先初始化 timer 模块。 */
    (void)TimerInit();
    (void)UbsShmReadyGuard();

    /* 用独立 ShmList 覆盖 添加/查重/清理回调/销毁 的完整路径 */
    ShmList *shmList = NULL;
    if (InitShmTimer(&shmList) == HLC_OK && shmList != NULL) {
        SHM listShm;
        (void)memset(&listShm, 0, sizeof(listShm));
        (void)snprintf(listShm.name, sizeof(listShm.name), "HLC_FUZZ_LIST_SHM");
        listShm.len = 64;
        uint8_t listFake[64] = {0};
        listShm.addr = listFake;
        (void)AddShmToList(shmList, &listShm);
        (void)IsExistInShmList(shmList, &listShm);
        (void)UbsShmCallback(shmList);
        (void)DestroyShmTimer(shmList);
    }

    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        SHM shm;
        (void)memset(&shm, 0, sizeof(shm));
        (void)snprintf(shm.name, sizeof(shm.name), "HLC_FUZZ_SHM_%d", FuzzInt(0, 1, 0, 8, "nameIdx"));
        shm.len = (size_t)FuzzInt(1, 64, 0, 4096, "len");
        uint8_t fake[64] = {0};
        shm.addr = FuzzBool(2, "hasAddr") ? fake : NULL;
        int prot = FuzzInt(3, PROT_READ | PROT_WRITE, 0, 0xFF, "prot");
        (void)UbsShmLocalMalloc(&shm);
        (void)UbsShmRemoteMalloc(&shm);
        (void)UbsShmLocalMmap(&shm, prot);
        (void)UbsShmMunmap(&shm);
        (void)UbsShmFree(&shm);
        (void)UbsShmLocalFree(&shm);
        (void)UbsShmRemoteFree(&shm);
        UbsMemLoggerPrint(FuzzInt(4, 0, 0, 8, "level"), FuzzBool(5, "nullMsg") ? NULL : "fuzz msg");
        char cbName[32];
        (void)snprintf(cbName, sizeof(cbName), "HLC_FUZZ_%d", FuzzInt(6, 0, 0, 16, "cbIdx"));
        (void)UbEventCallback(FuzzBool(7, "nullCbName") ? NULL : cbName,
            (ubsmem_fault_type_t)FuzzInt(8, 0, 0, 8, "faultType"));
        (void)UbsShmCallback(NULL);
        (void)IsExistInShmList(NULL, NULL);
        (void)AddShmToList(NULL, NULL);
        (void)DestroyShmTimer(NULL);
        (void)UbsShmAddTimer(NULL);
        (void)UbsRemapMulticastInheritedShm();
    }
    DT_FUZZ_END()

    UbsShmReinitAfterFork();
    ShmUbsResetLockAfterFork();
    (void)UbsMemForkPrepare();
    (void)UbsMemForkParent();
    (void)UbsMemForkChild();
    (void)UbsMemForkChildKeep();
    (void)UbsShmFini();
}

/* ---------------- UB 共享内存 / UBR 管理模块 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_STAT_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_stat";
    /* 不启动统计定时器，避免定时器线程与本用例并发调用打印函数
     * （statistics.c 的 g_printfTaskStats 为全局单缓冲，并发会 UAF）。 */
    (void)mkdir(HLC_STATISTICS_PATH, 0750);
    /* 打印函数按 maxSystemFd 遍历，临时收紧上界，避免遍历百万级 fd 拖慢用例 */
    uint32_t oldMaxFd = g_hlcConfig->maxSystemFd;
    g_hlcConfig->maxSystemFd = 64;

    DT_FUZZ_START(0, FUZZ_TIMES_STAT, corpusPath, 0)
    {
        int fd = FuzzInt(0, 3, 0, 63, "fd");
        int type = FuzzInt(1, 0, 0, LATENCY_TASK_TYPE_NUM - 1, "type");
        (void)InitFdStats(fd);
        LatencyEnd((uint32_t)fd, (LatencyTaskType)type, 0);
        FILE *statFile = tmpfile();
        if (statFile != NULL) {
            (void)HlcPrintfDelayStatInfo(statFile);
            (void)HlcPrintfLinkInfo(statFile);
            (void)HlcPrintfUbEventInfo(statFile);
            (void)fclose(statFile);
        }
        (void)HlcPrintfLatencyFullData((LatencyTaskType)type, (uint32_t)fd, "/tmp");
        /* 连接/关闭时延打印：要求 runtimeSlotSize==1，且需先有非零时延数据 */
        for (int t = 0; t < LATENCY_TASK_TYPE_NUM; t++) {
            if (LATENCY_TYPE_ATTR[t].runtimeSlotSize != 1) {
                continue;
            }
            LatencyEnd((uint32_t)fd, (LatencyTaskType)t, 0);
            (void)HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, (LatencyTaskType)t, (uint32_t)fd);
            LatencyEnd((uint32_t)fd, (LatencyTaskType)t, 0);
            PrintfConnectDelay((uint32_t)fd, (LatencyTaskType)t);
            LatencyEnd((uint32_t)fd, (LatencyTaskType)t, 0);
            PrintfCloseDelay((uint32_t)fd, (LatencyTaskType)t);
        }
        /* 定时器回调入口（未启动定时器，这里串行调用，覆盖文件打开/加锁/落盘路径） */
        g_hlcConfig->statPrintfSwitch = STAT_UP;
        (void)HlcPrintfDelayStatInfoCallBack(NULL);
        g_hlcConfig->statPrintfSwitch = STAT_UP;
        (void)HlcPrintfLinkInfoCallBack(NULL);
        g_hlcConfig->statPrintfSwitch = STAT_UP;
        (void)HLCPrintfUbEventCallBack(NULL);
        (void)DestroyFdStats(fd);
    }
    DT_FUZZ_END()

    /* 参数校验/错误分支 */
    (void)HlcPrintfLatencyFullData((LatencyTaskType)0, 0, NULL);
    (void)HlcPrintfLatencyFullData((LatencyTaskType)0, 0, "/nonexistent_hlc_dir/sub");
    (void)HlcPrintfDelayStatInfo(NULL);
    (void)HlcPrintfUbEventInfo(NULL);
    (void)HlcPrintfLinkInfo(NULL);
    (void)HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, TCP_RTT_LATENCY, 0);
    PrintfConnectDelay(0, (LatencyTaskType)-1);
    PrintfCloseDelay(0, (LatencyTaskType)-1);

    /* 统计模块初始化/反初始化/定时器创建（周期拉长，避免回调与主线程并发） */
    uint32_t oldCycle = g_hlcConfig->statPrintfCycle;
    uint32_t oldSwitch = g_hlcConfig->statPrintfSwitch;
    g_hlcConfig->statPrintfCycle = 3600;
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    (void)HlcStatInit();
    HlcStatResetLockAfterFork();
    HlcStatReArmAfterFork();
    (void)HlcStatTimerCreate(HLC_DELAY_FILE_BASE_NAME, HLC_STAT_FILE_EXTENSION);
    (void)HlcStatTimerCreate("unknown_base", HLC_STAT_FILE_EXTENSION);
    HlcStatDeInit();
    g_hlcConfig->statPrintfSwitch = STAT_OFF;
    (void)HlcStatInit();
    HlcStatDeInit();
    g_hlcConfig->statPrintfCycle = oldCycle;
    g_hlcConfig->statPrintfSwitch = oldSwitch;
    g_hlcConfig->maxSystemFd = oldMaxFd;

    /* 构造 listener/link/UB 事件计数，覆盖打印循环与控制字符清洗 */
    (void)UbrMgrInit();
    uint64_t oldUbEventCnt = g_ubEventCnt;
    uint32_t oldListenerNum = g_ubrMgr.listenerNum;
    uint32_t oldLinkNum = g_linkInfoMgr.linkNum;
    g_ubEventCnt = 1;
    if (g_ubrMgr.listenerMgr != NULL && g_ubrMgr.listenerMgrUnitStatus != NULL &&
        g_ubrMgr.listenerCap > 0) {
        g_ubrMgr.listenerNum = 1;
        g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
        (void)snprintf(g_ubrMgr.listenerMgr[0].listenerShm.name,
            sizeof(g_ubrMgr.listenerMgr[0].listenerShm.name), "bad\x01name");
    }
    if (g_linkInfoMgr.allLinkInfo != NULL && g_linkInfoMgr.linkMgrUnitStatus != NULL &&
        g_hlcConfig->ubrMaxManagedNum > 0) {
        g_linkInfoMgr.linkNum = 1;
        g_linkInfoMgr.linkMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
        (void)snprintf(g_linkInfoMgr.allLinkInfo[0].connectName,
            sizeof(g_linkInfoMgr.allLinkInfo[0].connectName), "conn\x7fname");
        (void)snprintf(g_linkInfoMgr.allLinkInfo[0].listenerName,
            sizeof(g_linkInfoMgr.allLinkInfo[0].listenerName), "lis\x02name");
    }
    FILE *infoFile = tmpfile();
    if (infoFile != NULL) {
        (void)HlcPrintfLinkInfo(infoFile);
        (void)HlcPrintfUbEventInfo(infoFile);
        (void)fclose(infoFile);
    }
    g_ubEventCnt = oldUbEventCnt;
    g_ubrMgr.listenerNum = oldListenerNum;
    g_linkInfoMgr.linkNum = oldLinkNum;
    if (g_ubrMgr.listenerMgrUnitStatus != NULL && g_ubrMgr.listenerCap > 0) {
        g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_FREE;
    }
    if (g_linkInfoMgr.linkMgrUnitStatus != NULL && g_hlcConfig->ubrMaxManagedNum > 0) {
        g_linkInfoMgr.linkMgrUnitStatus[0] = UBR_MGR_UNIT_FREE;
    }
    UbrMgrFini();
}

/* ---------------- 时延统计 / IP 工具 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_STAT_INIT_DTFUZZ) {
    uint32_t oldSwitch = g_hlcConfig->statPrintfSwitch;
    int oldCycle = g_hlcConfig->statPrintfCycle;
    /* 周期拉到最大，避免定时器在本用例执行期间触发回调 */
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    g_hlcConfig->statPrintfCycle = STAT_MAX_CYCLE;
    (void)HlcStatInit();
    /* 定时器已存在，ReArm 会重建统计定时器，覆盖 fork 后重新挂载路径 */
    HlcStatReArmAfterFork();
    HlcStatDeInit();
    g_hlcConfig->statPrintfSwitch = oldSwitch;
    g_hlcConfig->statPrintfCycle = oldCycle;
}

/* ---------------- dump 落盘：让 flush 定时器真正跑一轮 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_STAT_LATENCY_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_stat_latency";
    (void)mkdir(HLC_STATISTICS_PATH, 0750);
    uint32_t oldSwitch = g_hlcConfig->statPrintfSwitch;
    uint32_t oldMaxFd = g_hlcConfig->maxSystemFd;
    g_hlcConfig->statPrintfSwitch = STAT_UP;
    g_hlcConfig->maxSystemFd = 64;

    DT_FUZZ_START(0, FUZZ_TIMES_STAT, corpusPath, 0)
    {
        int fd = FuzzInt(0, 3, 0, 63, "fd");
        int type = FuzzInt(1, 0, 0, LATENCY_TASK_TYPE_NUM - 1, "type");
        if (InitFdStats(fd) != HLC_OK) {
            continue;
        }
        LatencyEnd((uint32_t)fd, (LatencyTaskType)type, 0);
        PrintfConnectDelay((uint32_t)fd, (LatencyTaskType)type);
        PrintfCloseDelay((uint32_t)fd, (LatencyTaskType)type);
        (void)HlcPrintfLinkDelayInfo(HLC_DELAY_FILE_BASE_NAME, (LatencyTaskType)type, (uint32_t)fd);
        (void)HlcPrintfLatencyFullData((LatencyTaskType)type, (uint32_t)fd, "/tmp");
        (void)DestroyFdStats(fd);
    }
    DT_FUZZ_END()

    HlcStatResetLockAfterFork();
    HlcStatReArmAfterFork();
    g_hlcConfig->statPrintfSwitch = oldSwitch;
    g_hlcConfig->maxSystemFd = oldMaxFd;
}

/* ---------------- 统计模块：初始化/去初始化（含备份与定时器创建） ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_TIMER_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_timer";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        struct itimerspec ts;
        (void)memset(&ts, 0, sizeof(ts));
        ts.it_value.tv_sec = (time_t)FuzzInt(0, 0, 0, 2, "sec");
        ts.it_value.tv_nsec = (long)FuzzInt(1, 1000000, 0, 999999999, "nsec");
        ts.it_interval.tv_sec = (time_t)FuzzInt(2, 0, 0, 2, "isec");
        ts.it_interval.tv_nsec = (long)FuzzInt(3, 0, 0, 999999999, "insec");
        int fd = TimerStart(&ts, FuzzTimerCallback, NULL, NULL);
        if (fd >= 0) {
            (void)GetTimerFdCtxStatFilePath(fd);
            (void)TimerFdCtxValidate((uint32_t)fd);
            (void)GetActiveTimerNum();
            DeleteTimerSafe((uint32_t)fd);
        }
        (void)TimerFdCtxValidate((uint32_t)FuzzInt(4, 0, 0, 4096, "badFd"));
        DeleteTimerSafe((uint32_t)FuzzInt(5, 0, 0, 4096, "badFd2"));
        DeleteTimer((uint32_t)FuzzInt(6, 0, 0, 4096, "badFd3"));
        char path[64];
        (void)snprintf(path, sizeof(path), "/tmp/hlc_hb_%d.txt", FuzzInt(7, 0, 0, 8, "hbIdx"));
        PrintHeartbeatInfo(path, "fuzz heartbeat %d", 1);
    }
    DT_FUZZ_END()
}

/* ---------------- UDP 工具函数 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_UBR_MGR_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_ubr_mgr";
    /* 先初始化管理器，才能覆盖分配/释放与 trx/listener 获取释放的成功路径 */
    (void)UbrMgrInit();
    UbrMgrResetLockAfterFork();
    UbrForkBarrierWriteLock();
    UbrForkBarrierWriteUnlock();
    UbrTrxResetLockAfterFork();
    for (int taskType = 0; taskType < (int)UBR_TASK_STEP_NUM; taskType++) {
        (void)UbrSetTimeout((UbrTaskStep)taskType, 100);
    }
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        uint32_t cap = (uint32_t)FuzzInt(0, 4, 0, (1 << 20), "cap");
        uint32_t maxCnt = 0;
        (void)GetHlcDealMsgMaxCnt(cap, &maxCnt);
        (void)UbrHasLiveInheritedConnection();
        (void)UbrCollectLocalInheritedShm(NULL);
        (void)UbrReinitInheritedShmAddrs(NULL, 0);
        UbrTrx *trx = NULL;
        if (AcquireUbrTrxFromMgr(&trx) == HLC_OK && trx != NULL) {
            (void)ReleaseUbrTrxFromMgr(trx);
        }
        UbrListener *listener = NULL;
        if (AcquireUbrListenerFromMgr(&listener) == HLC_OK && listener != NULL) {
            (void)ReleaseUbrListenerFromMgr(listener);
        }
        (void)UbrTrxForkBumpLiveTcpTrxs();
        UbrTrxForkRollbackLiveTcpTrxs();
        (void)UbrListenerForkBumpLive();
        UbrListenerForkRollbackLive();
        (void)UbrReArmInheritedHeartbeats();
        (void)UbrReArmInheritedCloseTimers();
    }
    DT_FUZZ_END()

    /* UB 故障事件回调：构造 listener 命中项，覆盖故障码映射与资源清理分支 */
    if (g_ubrMgr.listenerMgr != NULL && g_ubrMgr.listenerMgrUnitStatus != NULL &&
        g_ubrMgr.listenerCap > 0) {
        g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_USED;
        (void)snprintf(g_ubrMgr.listenerMgr[0].listenerShm.name,
            sizeof(g_ubrMgr.listenerMgr[0].listenerShm.name), "HLC_FUZZ_UBEVENT");
        (void)UbEventCallback("HLC_FUZZ_UBEVENT", UBMEM_HEALTHY);
        (void)UbEventCallback("HLC_FUZZ_UBEVENT", (ubsmem_fault_type_t)9999);
        (void)UbEventCallback(NULL, UBMEM_HEALTHY);
        g_ubrMgr.listenerMgrUnitStatus[0] = UBR_MGR_UNIT_FREE;
    }
    UbrMgrFini();
}

/* ---------------- 已建链数据面：sendmsg/recvmsg ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_UDP_MGR_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_udp_mgr";
    DT_FUZZ_START(0, FUZZ_TIMES_SLOW, corpusPath, 0)
    {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0) {
            continue;
        }
        struct sockaddr_in localAddr;
        FillAddr(&localAddr, AF_INET, FuzzPort(0), false);
        (void)bind(fd, (const struct sockaddr *)&localAddr, sizeof(localAddr));
        Socket *sock = ((uint32_t)fd < g_socketMgr.capacity) ? g_socketMgr.table[fd] : NULL;
        if (sock != NULL && sock->type == SOCKET_TYPE_UDP) {
            UdpSocket *udpSock = GET_UDP_SOCKET(sock);
            uint8_t buf[64] = {0};
            (void)UdpSocketRecv(udpSock, buf, sizeof(buf), MSG_DONTWAIT);
            (void)UdpSocketRecvfrom(udpSock, buf, sizeof(buf), MSG_DONTWAIT, NULL, NULL);
            (void)ConstructRdList(udpSock, RD_EPOLL);
            char shmName[128];
            (void)snprintf(shmName, sizeof(shmName), "HLC_%08X:%04X_%u_%08X:%04X_%u_C",
                (uint32_t)FuzzInt(1, 0x7F000001, 0, 0x7FFFFFFF, "ipA"),
                (uint32_t)FuzzInt(2, 50000, 0, 65535, "portA"),
                (uint32_t)FuzzInt(3, 1, 0, 8, "nodeA"),
                (uint32_t)FuzzInt(4, 0x7F000002, 0, 0x7FFFFFFF, "ipB"),
                (uint32_t)FuzzInt(5, 50001, 0, 65535, "portB"),
                (uint32_t)FuzzInt(6, 1, 0, 8, "nodeB"));
            /* HLC1204 起 AfterUdpSocketClose 增加 trx 入参，这里传零初始化桩覆盖异常路径 */
            UbrTrx dummyTrx = {0};
            (void)AfterUdpSocketClose(shmName, sock, fd, &dummyTrx);
        }
        close(fd);
    }
    DT_FUZZ_END()
}

/* ---------------- UBS 共享内存模块 ---------------- */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_UDP_UTILS_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_udp_utils";
    DT_FUZZ_START(0, FUZZ_TIMES, corpusPath, 0)
    {
        char name[128];
        (void)snprintf(name, sizeof(name), "HLC_%08X:%04X_%u_%08X:%04X_%u_%c",
            (uint32_t)FuzzInt(0, 0x7F000001, 0, 0x7FFFFFFF, "ipA"),
            (uint32_t)FuzzInt(1, 50000, 0, 65535, "portA"),
            (uint32_t)FuzzInt(2, 1, 0, 8, "nodeA"),
            (uint32_t)FuzzInt(3, 0xE1000001, 0, 0x7FFFFFFF, "ipB"),
            (uint32_t)FuzzInt(4, 50000, 0, 65535, "portB"),
            (uint32_t)FuzzInt(5, 1, 0, 8, "nodeB"),
            FuzzBool(6, "isClient") ? 'C' : 'S');
        int trxType = FuzzInt(7, 0, 0, 4, "trxType");
        (void)CheckMemNameFormat(name, (UDP_TRX_TYPE)trxType);

        struct sockaddr_in local;
        FillAddr(&local, AF_INET, (int)FuzzInt(8, 50000, 0, 65535, "localPort"), false);
        struct sockaddr_in remote;
        (void)memset(&remote, 0, sizeof(remote));
        (void)GetRemoteAddrFromMemName(name, (const struct sockaddr *)&local,
            (struct sockaddr *)&remote, (UDP_TRX_TYPE)FuzzInt(9, 0, 0, 4, "trxType2"));

        struct sockaddr_in addr;
        (void)memset(&addr, 0, sizeof(addr));
        (void)Index2Ip((uint32_t)FuzzInt(10, 0, 0, 200, "ipIdx"),
            (uint32_t)FuzzInt(11, 0, 0, 2000, "portIdx"), (struct sockaddr *)&addr);
    }
    DT_FUZZ_END()
    UdpUtilsResetLockAfterFork();
}

/* UDP 管理模块内部接口：接收封装、rdlist 重建、异步关闭回调 */

TEST_F(DtfuzzAllInterceptTest, ALL_INFRA_UDP_UTILS2_DTFUZZ) {
    char corpusPath[] = "./corpus/all_infra_udp_utils2";
    DT_FUZZ_START(0, FUZZ_TIMES_SHM, corpusPath, 0)
    {
        UdpTrxRdlist rd;
        (void)memset(&rd, 0, sizeof(rd));
        (void)InitUdpSocketRdList(&rd);
        DestroyUdpSocketRdlist(&rd);
        DestroyUdpSocketRdlist(NULL);
        (void)InitUdpSocketRdList(NULL);

        UdpTrxTable table;
        (void)memset(&table, 0, sizeof(table));
        (void)InitUdpSocketTrxTable(&table);
        DestroyUdpSocketTrxTable(&table);
        DestroyUdpSocketTrxTable(NULL);
        (void)InitUdpSocketTrxTable(NULL);

        UdpSocket *sock = (UdpSocket *)calloc(1, sizeof(UdpSocket));
        if (sock == NULL) {
            continue;
        }
        sock->sock.fd = FuzzInt(0, 3, 0, 1023, "fd");
        sock->connectedAddrSet = (uint8_t)FuzzBool(1, "conn");
        (void)ConstructRdList(sock, RD_NORMAL);
        (void)ConstructRdList(sock, RD_EPOLL);

        /* 构造 1x1 的 trxTable，让 FillRdList 走正常分支 */
        sock->trxTable.portRangeSize = 1;
        sock->trxTable.ipAddrRangeSize = 1;
        sock->trxTable.components = (UdpTrxComponent **)calloc(1, sizeof(UdpTrxComponent *));
        if (sock->trxTable.components != NULL) {
            sock->trxTable.components[0] = (UdpTrxComponent *)calloc(1, sizeof(UdpTrxComponent));
        }
        (void)ConstructRdList(sock, RD_NORMAL);
        DestroyUdpSocketRdlist(&sock->rdlist);
        DestroyUdpSocketRdlist(&sock->epollRdList);

        struct sockaddr_in dst;
        FillAddr(&dst, AF_INET, (int)FuzzInt(2, 50000, 0, 65535, "port"), false);
        (void)GetValidAddress(sock, NULL);
        (void)GetValidAddress(sock, (const struct sockaddr *)&dst);
        (void)GetTrxComponent(sock, (const struct sockaddr *)&dst);
        (void)IsPortReuse(sock, &dst, true);
        (void)IsPortReuse(sock, &dst, false);

        if (sock->trxTable.components != NULL) {
            free(sock->trxTable.components[0]);
            free(sock->trxTable.components);
        }
        free(sock);
    }
    DT_FUZZ_END()
}

/* ---------------- fork ---------------- */

