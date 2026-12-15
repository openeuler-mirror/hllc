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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <string>
#include <vector>
#include "gtest/gtest.h"
#include "common.h"
#include "common_stub.h"
#include "stub.h"
#include "hlc.h"
#include "hlc_config.h"
#include "dump_mgr.h"

#define DUMP_UT_DIR         "/tmp/hlc_dump_ut"
#define DUMP_UT_FILE_PREFIX "tx_"

class DumpMgrTest : public ::testing::Test {
public:
    DumpMgrTest() {}
    virtual ~DumpMgrTest() {}

    static void SetUpTestCase()
    {
        ASSERT_EQ(HlcInit(), HLC_OK);
    }
    static void TearDownTestCase()
    {
        HlcFini();
    }

protected:
    void SetUp() override
    {
        ASSERT_NE(g_hlcConfig, (void *)nullptr);
        /* 保存现场，用例结束后恢复，避免污染其他测试 */
        savedEnable_ = g_hlcConfig->dumpEnable;
        savedValid_ = g_hlcConfig->dumpConfigValid;
        savedFlushUs_ = g_hlcConfig->dumpFlushIntervalUs;
        savedMaxBytes_ = g_hlcConfig->dumpMaxFileBytes;
        (void)strncpy_s(savedPath_, sizeof(savedPath_), g_hlcConfig->dumpPath, MAX_FILE_PATH_LEN - 1);
        RemoveDumpDir();
    }

    void TearDown() override
    {
        DumpStop(); // 幂等，未运行时直接返回
        g_hlcConfig->dumpEnable = savedEnable_;
        g_hlcConfig->dumpConfigValid = savedValid_;
        g_hlcConfig->dumpFlushIntervalUs = savedFlushUs_;
        g_hlcConfig->dumpMaxFileBytes = savedMaxBytes_;
        (void)strncpy_s(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath), savedPath_, MAX_FILE_PATH_LEN - 1);
        RemoveDumpDir();
    }

    static int CreateDumpDir(void)
    {
        if (mkdir(DUMP_UT_DIR, 0700) == 0 || errno == EEXIST) {
            return 0;
        }
        return -1;
    }

    static void RemoveDumpDir(void)
    {
        DIR *dir = opendir(DUMP_UT_DIR);
        if (dir != nullptr) {
            struct dirent *ent = nullptr;
            char path[MAX_FILE_PATH_LEN] = {0};
            while ((ent = readdir(dir)) != nullptr) {
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                    continue;
                }
                (void)snprintf(path, sizeof(path), "%s/%s", DUMP_UT_DIR, ent->d_name);
                (void)remove(path);
            }
            (void)closedir(dir);
        }
        (void)rmdir(DUMP_UT_DIR);
    }

    /* 统计目录下 tx_*.pcap 文件个数与总字节数 */
    static void CollectDumpFiles(uint32_t *fileCnt, uint64_t *totalBytes)
    {
        *fileCnt = 0;
        *totalBytes = 0;
        DIR *dir = opendir(DUMP_UT_DIR);
        if (dir == nullptr) {
            return;
        }
        struct dirent *ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (strncmp(ent->d_name, DUMP_UT_FILE_PREFIX, strlen(DUMP_UT_FILE_PREFIX)) != 0) {
                continue;
            }
            char path[MAX_FILE_PATH_LEN] = {0};
            (void)snprintf(path, sizeof(path), "%s/%s", DUMP_UT_DIR, ent->d_name);
            struct stat st;
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
                (*fileCnt)++;
                *totalBytes += (uint64_t)st.st_size;
            }
        }
        (void)closedir(dir);
    }

    /* 把配置切成“可正常启用 dump”的状态 */
    void EnableDumpConfig(void)
    {
        ASSERT_EQ(CreateDumpDir(), 0);
        g_hlcConfig->dumpEnable = 1;
        g_hlcConfig->dumpConfigValid = 1;
        g_hlcConfig->dumpFlushIntervalUs = 1000;
        g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_BYTES_DEFAULT;
        ASSERT_EQ(strncpy_s(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath),
            DUMP_UT_DIR, MAX_FILE_PATH_LEN - 1), 0);
    }

    static DumpPktMeta MakeMeta(uint8_t proto)
    {
        DumpPktMeta meta;
        (void)memset_s(&meta, sizeof(meta), 0, sizeof(meta));
        meta.protocol = proto;
        meta.srcIp = htonl(0x0A000001); // 10.0.0.1
        meta.dstIp = htonl(0x0A000002); // 10.0.0.2
        meta.srcPort = htons(50000);
        meta.dstPort = htons(50001);
        return meta;
    }

    uint32_t savedEnable_ = 0;
    int savedValid_ = 1;
    uint32_t savedFlushUs_ = 0;
    uint32_t savedMaxBytes_ = 0;
    char savedPath_[MAX_FILE_PATH_LEN] = {0};
};

/* ****************************************************************************
测试用例描述: dump 未启用时 DumpInit 直接返回成功且不创建资源
预期结果: 返回 DUMP_OK，DumpPut 因环形缓冲区未就绪返回 DUMP_ERROR
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_DISABLED) {
    g_hlcConfig->dumpEnable = 0;
    g_hlcConfig->dumpConfigValid = 1;
    EXPECT_EQ(DumpInit(), DUMP_OK);

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[16] = {0};
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_ERROR);
}

/* ****************************************************************************
测试用例描述: dump 配置非法时 DumpInit 返回失败
预期结果: dumpConfigValid=0 -> DUMP_ERROR
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_INVALID_CONFIG) {
    g_hlcConfig->dumpEnable = 1;
    g_hlcConfig->dumpConfigValid = 0;
    EXPECT_EQ(DumpInit(), DUMP_ERROR);
}

/* ****************************************************************************
测试用例描述: dump 输出目录不存在时初始化失败
预期结果: 返回 DUMP_ERROR，且不残留线程/环形缓冲区
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_BAD_PATH) {
    g_hlcConfig->dumpEnable = 1;
    g_hlcConfig->dumpConfigValid = 1;
    g_hlcConfig->dumpFlushIntervalUs = 1000;
    g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_BYTES_DEFAULT;
    ASSERT_EQ(strncpy_s(g_hlcConfig->dumpPath, sizeof(g_hlcConfig->dumpPath),
        "/tmp/hlc_dump_ut_not_exist_dir", MAX_FILE_PATH_LEN - 1), 0);
    EXPECT_EQ(DumpInit(), DUMP_ERROR);
}

/* ****************************************************************************
测试用例描述: flush 周期为 0 时初始化失败
预期结果: 返回 DUMP_ERROR
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_ZERO_FLUSH_INTERVAL) {
    EnableDumpConfig();
    g_hlcConfig->dumpFlushIntervalUs = 0;
    EXPECT_EQ(DumpInit(), DUMP_ERROR);
}

/* ****************************************************************************
测试用例描述: dump_max_file_bytes 小于最小值时初始化失败
预期结果: 返回 DUMP_ERROR
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_SMALL_MAX_FILE_BYTES) {
    EnableDumpConfig();
    g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_MIN_BYTES - 1;
    EXPECT_EQ(DumpInit(), DUMP_ERROR);
}

/* ****************************************************************************
测试用例描述: DumpPut 参数非法
预期结果: NULL 元信息 / NULL 数据 / 非法方向 / 非法协议 / 长度为 0 分别按约定返回
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_PUT_INVALID_PARAM) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[8] = {0};

    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, nullptr, payload, sizeof(payload)), DUMP_ERROR);
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, nullptr, sizeof(payload)), DUMP_ERROR);
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_NUM, &meta, payload, sizeof(payload)), DUMP_ERROR);

    meta.protocol = 0xFF; // 非 TCP/UDP
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_ERROR);

    meta = MakeMeta(DUMP_PROTO_TCP);
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, 0), DUMP_OK); // 空载荷属正常空操作
}

/* ****************************************************************************
测试用例描述: 单次报文长度大于环形缓冲区容量时整份丢弃
预期结果: 返回 DUMP_ERROR，不写坏缓冲区
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_PUT_OVERSIZE_RECORD) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_UDP);
    uint8_t *big = (uint8_t *)malloc(DUMP_BUFFER_SIZE_BYTES + 1);
    ASSERT_NE(big, (void *)nullptr);
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, big, DUMP_BUFFER_SIZE_BYTES + 1), DUMP_ERROR);
    free(big);
}

/* ****************************************************************************
测试用例描述: 正常收发路径 dump 落盘（TCP + UDP），停止后文件存在且含 pcap 全局头
预期结果: tx_*.pcap 文件被创建，大小 > 24 字节全局头
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_PUT_AND_FLUSH) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    uint8_t payload[64];
    (void)memset_s(payload, sizeof(payload), 0xA5, sizeof(payload));
    DumpPktMeta tcpMeta = MakeMeta(DUMP_PROTO_TCP);
    DumpPktMeta udpMeta = MakeMeta(DUMP_PROTO_UDP);

    for (int i = 0; i < 8; i++) {
        EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &tcpMeta, payload, sizeof(payload)), DUMP_OK);
        EXPECT_EQ(DumpPut(DUMP_DIRECTION_RX, &udpMeta, payload, sizeof(payload)), DUMP_OK);
    }
    /* 等待落盘线程被 flush 定时器唤醒并完成写出 */
    (void)usleep(300 * 1000);

    DumpStop();

    uint32_t fileCnt = 0;
    uint64_t totalBytes = 0;
    CollectDumpFiles(&fileCnt, &totalBytes);
    EXPECT_GE(fileCnt, 1u);
    EXPECT_GT(totalBytes, 24u); // 至少包含 pcap 全局头
}

/* ****************************************************************************
测试用例描述: DumpStop 重复调用幂等
预期结果: 第二次调用直接返回，不重复 join / 重复 close fd
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_STOP_IDEMPOTENT) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    DumpStop();
    DumpStop(); // 未运行时直接返回
    SUCCEED();
}

/* ****************************************************************************
测试用例描述: 未初始化时调用 DumpStop
预期结果: 直接返回，不访问未初始化资源
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_STOP_WITHOUT_INIT) {
    DumpStop();
    SUCCEED();
}

/* ****************************************************************************
测试用例描述: DumpInit 重复调用
预期结果: 第二次返回 DUMP_OK（告警“已初始化”），不重复创建线程
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_TWICE) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);
    EXPECT_EQ(DumpInit(), DUMP_OK);
}

static void *ConcurrentDumpStop(void *args)
{
    UNREFERENCE_PARAM(args);
    DumpStop();
    return nullptr;
}

/* ****************************************************************************
测试用例描述: 并发调用 DumpStop（覆盖 #4 一次性停机守卫）
预期结果: 两线程均正常返回，不出现重复 pthread_join / 重复 close eventFd
**************************************************************************** */
TEST_F(DumpMgrTest, TEST_DUMP_STOP_CONCURRENT) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    pthread_t t1;
    pthread_t t2;
    ASSERT_EQ(pthread_create(&t1, nullptr, ConcurrentDumpStop, nullptr), 0);
    ASSERT_EQ(pthread_create(&t2, nullptr, ConcurrentDumpStop, nullptr), 0);
    (void)pthread_join(t1, nullptr);
    (void)pthread_join(t2, nullptr);
    SUCCEED();
}

/* ****************************************************************************
测试用例描述: DumpStop 与 DumpPut 并发（覆盖 #1 释放缓冲区与在途生产者互斥）
预期结果: 生产线程不会因缓冲区被释放而崩溃，DumpPut 返回 DUMP_OK/DUMP_ERROR 均可
**************************************************************************** */
static void *ConcurrentDumpPut(void *args)
{
    UNREFERENCE_PARAM(args);
    DumpPktMeta meta;
    (void)memset_s(&meta, sizeof(meta), 0, sizeof(meta));
    meta.protocol = DUMP_PROTO_TCP;
    meta.srcPort = htons(50000);
    meta.dstPort = htons(50001);
    uint8_t payload[32] = {0};
    for (int i = 0; i < 20000; i++) {
        (void)DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload));
    }
    return nullptr;
}

TEST_F(DumpMgrTest, TEST_DUMP_STOP_WITH_PRODUCER) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    pthread_t producer;
    ASSERT_EQ(pthread_create(&producer, nullptr, ConcurrentDumpPut, nullptr), 0);
    (void)usleep(20 * 1000);
    DumpStop(); // 与在途生产者并发停机
    (void)pthread_join(producer, nullptr);
    SUCCEED();
}

/* ****************************************************************************
以下用例覆盖 dump 文件滚动与存储故障（R03/R05）：
文件名冲突时递增序号不覆盖历史文件；单文件超阈值时滚动；打开失败进入全局停采。
**************************************************************************** */

/* 预创建占位文件，构造指定路径 */
static int CreatePlaceholderFile(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        return -1;
    }
    (void)close(fd);
    return 0;
}

/* 候选文件名已被占用（EEXIST）时递增序号，不覆盖历史文件（R05） */
TEST_F(DumpMgrTest, TEST_DUMP_OPEN_FILE_EEXIST_INCREMENT) {
    EnableDumpConfig();
    char occupied[MAX_FILE_PATH_LEN] = {0};
    ASSERT_GT(snprintf(occupied, sizeof(occupied), "%s/tx_%d_00000.pcap", DUMP_UT_DIR, (int)getpid()), 0);
    ASSERT_EQ(CreatePlaceholderFile(occupied), 0);

    ASSERT_EQ(DumpInit(), DUMP_OK);

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[32] = {0};
    for (int i = 0; i < 4; i++) {
        EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_OK);
    }
    (void)usleep(300 * 1000);
    DumpStop();

    /* 占位文件仍存在（未被覆盖），且新增了序号 00001 的文件 */
    struct stat st;
    ASSERT_EQ(stat(occupied, &st), 0);
    EXPECT_EQ(st.st_size, 0); // 占位文件保持 0 字节，未被写入

    char next[MAX_FILE_PATH_LEN] = {0};
    ASSERT_GT(snprintf(next, sizeof(next), "%s/tx_%d_00001.pcap", DUMP_UT_DIR, (int)getpid()), 0);
    EXPECT_EQ(stat(next, &st), 0);
    EXPECT_GT(st.st_size, 24); // 新文件含 pcap 全局头
}

/* 单文件超过 dump_max_file_bytes 时滚动到下一个序号文件 */
TEST_F(DumpMgrTest, TEST_DUMP_FILE_ROLLING) {
    EnableDumpConfig();
    /* 最小阈值 1MiB；每条记录 = 16B pcap 头 + 4+20+20+payload */
    g_hlcConfig->dumpMaxFileBytes = DUMP_MAX_FILE_MIN_BYTES;
    ASSERT_EQ(DumpInit(), DUMP_OK);

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[1024];
    (void)memset_s(payload, sizeof(payload), 0x5A, sizeof(payload));
    /* 1300 条 * ~1084B ≈ 1.4MiB，必然触发一次滚动 */
    for (int i = 0; i < 1300; i++) {
        (void)DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload));
    }
    (void)usleep(500 * 1000);
    DumpStop();

    uint32_t fileCnt = 0;
    uint64_t totalBytes = 0;
    CollectDumpFiles(&fileCnt, &totalBytes);
    EXPECT_GE(fileCnt, 2u); // 至少滚动出两个文件
    EXPECT_GT(totalBytes, (uint64_t)DUMP_MAX_FILE_MIN_BYTES);
}

/* 候选名连续被占用（EEXIST）超过上限后进入 R03 全局停采：
 * 后续 DumpPut 立即返回错误，且不自动恢复。
 *
 * openat(O_WRONLY|O_CREAT|O_EXCL) 遇到已存在的路径（含同名目录）返回的都是 EEXIST，
 * 不会返回 EISDIR，因此只能通过“序号递增重试次数耗尽”触发停采。
 * 这里预先占满从当前序号起的 DUMP_OPEN_EEXIST_MAX_RETRY 个候选名。 */
TEST_F(DumpMgrTest, TEST_DUMP_ENTER_FAULT_ON_OPEN_FAIL) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    /* 目录在 DumpInit 时已按 fd 固定，落盘线程只在该 fd 下按名字创建文件。
     * 占位名必须覆盖落盘线程实际尝试的序号区间：起始序号为 0，最多重试
     * DUMP_OPEN_EEXIST_MAX_RETRY 次，故占满 [0, DUMP_OPEN_EEXIST_MAX_RETRY) 即可。
     * 不能用 chmod 造不可写（UT 以 root 运行会绕过权限检查）。 */
    const int kOccupied = 64; // 与 DUMP_OPEN_EEXIST_MAX_RETRY 一致
    std::vector<std::string> occupied;
    occupied.reserve(kOccupied);
    for (int i = 0; i < kOccupied; ++i) {
        char name[MAX_FILE_PATH_LEN] = {0};
        ASSERT_GT(snprintf(name, sizeof(name), "%s/tx_%d_%05d.pcap",
            DUMP_UT_DIR, (int)getpid(), i), 0);
        ASSERT_EQ(mkdir(name, 0700), 0);
        occupied.emplace_back(name);
    }

    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[32] = {0};
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_OK);
    (void)usleep(400 * 1000); // 等落盘线程尝试打开并进入故障态

    /* 故障后 g_dumpEnable 被清 0：拦截点不再进入 DumpPut（DumpPut 自身不检查开关，
     * 由 DumpIsEnabled 在数据面入口拦截），且不自动恢复 */
    EXPECT_FALSE(DumpIsEnabled());
    (void)usleep(100 * 1000);
    EXPECT_FALSE(DumpIsEnabled());

    DumpStop();
    /* 删除占位目录，供 TearDown 正常清理 */
    for (const std::string &name : occupied) {
        (void)rmdir(name.c_str());
    }
}

/* 配置了 dump_cpu_cores 时落盘线程按配置绑核，InitDumpCpuSet 走完整循环 */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_WITH_CPU_CORES) {
    EnableDumpConfig();
    uint32_t savedSize = g_hlcConfig->dumpCpuCores.arraySize;
    uint32_t *savedArray = g_hlcConfig->dumpCpuCores.arrayList.intArray;

    uint32_t *cores = (uint32_t *)malloc(2 * sizeof(uint32_t));
    ASSERT_NE(cores, (void *)nullptr);
    cores[0] = 0;
    cores[1] = CPU_SETSIZE + 8; // 越界项应被跳过，不进入 cpuset
    g_hlcConfig->dumpCpuCores.arraySize = 2;
    g_hlcConfig->dumpCpuCores.arrayList.intArray = cores;

    EXPECT_EQ(DumpInit(), DUMP_OK);
    DumpStop();

    g_hlcConfig->dumpCpuCores.arraySize = savedSize;
    g_hlcConfig->dumpCpuCores.arrayList.intArray = savedArray;
    free(cores);
}

/* 落盘线程创建失败时 DumpInit 返回错误并撤销已准备资源（DumpInitFail） */
TEST_F(DumpMgrTest, TEST_DUMP_INIT_THREAD_FAIL) {
    EnableDumpConfig();
    Stub stub;
    stub.set(pthread_create, ReturnOsFail);
    EXPECT_EQ(DumpInit(), DUMP_ERROR);
    stub.reset(pthread_create);

    /* 失败后 dump 保持关闭，DumpPut 不写入 */
    EXPECT_FALSE(DumpIsEnabled());
    DumpPktMeta meta = MakeMeta(DUMP_PROTO_TCP);
    uint8_t payload[8] = {0};
    EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_ERROR);
}

/* 停机时仍有未落盘数据，DumpLogStopSummary 打印 pending 告警分支 */
TEST_F(DumpMgrTest, TEST_DUMP_STOP_WITH_PENDING) {
    EnableDumpConfig();
    ASSERT_EQ(DumpInit(), DUMP_OK);

    /* 立即停机，不给 flush 定时器机会，让环形缓冲区残留数据 */
    DumpPktMeta meta = MakeMeta(DUMP_PROTO_UDP);
    uint8_t payload[128] = {0};
    for (int i = 0; i < 4; i++) {
        EXPECT_EQ(DumpPut(DUMP_DIRECTION_TX, &meta, payload, sizeof(payload)), DUMP_OK);
    }
    DumpStop();
    SUCCEED();
}
