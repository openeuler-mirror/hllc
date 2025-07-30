/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include <iostream>
#include <stdio.h>
#include <string>
#include "gtest/gtest.h"
#include "hlc_config.h"
#include "hlc.h"
#include "hlc_config.h"
 
class HlcConfigTest : public ::testing::Test{
public:
    HlcConfigTest() {
    }
 
    virtual ~HlcConfigTest() {
    }
    static void SetUpTestCase()
    {
        HlcInit();
    }
    static void TearDownTestCase()
    {
        HlcConfigInit();
        HlcFini();
    }
protected:
    void SetUp() override {
        // 生成测试配置文件
        CreateTestConfig("test_config.json", "");
    }

    void TearDown() override {
        HlcConfigInit();
        // 清理生成的文件
        remove("test_config.json");
    }

    void CreateTestConfig(const char *filePath, const char *content){
        FILE *file = fopen(filePath, "w");
        if (file == NULL) {
            perror("无法打开文件");
            return;
        }

        // 写入JSON字符串
        fwrite(content, 1, strlen(content), file);
        fclose(file);
        return;
    }

    void PrintHlcConfig(void) {
        if (g_hlcConfig == NULL) {
            printf("HlcConfig is NULL\n");
            return;
        }

        printf("HlcConfig:\n");
        printf("  latencyStatSwitch: %u\n", g_hlcConfig->latencyStatNum);
        printf("  hlcLogLevel: %u\n", g_hlcConfig->hlcLogLevel);
        printf("  statPrintfSwitch: %u\n", g_hlcConfig->statPrintfSwitch);
        printf("  statPrintfCycle: %u\n", g_hlcConfig->statPrintfCycle);
        printf("  hlcMinPort: %u\n", g_hlcConfig->hlcMinPort);
        printf("  hlcMaxPort: %u\n", g_hlcConfig->hlcMaxPort);
        printf("  sendTimeout: %d\n", g_hlcConfig->sendTimeout);
        printf("  recvTimeout: %d\n", g_hlcConfig->recvTimeout);
        printf("  dataQueueSize: %u\n", g_hlcConfig->dataQueueSize);
        printf("  UpdateTailReadData: %u\n", g_hlcConfig->updateTailReadData);
        printf("  flyingIoTimeOut: %u\n", g_hlcConfig->flyingIoTimeOut);
        printf("  eventQTimerInterval: %u\n", g_hlcConfig->eventQTimerInterval);
        printf("  connectTimeout: %u\n", g_hlcConfig->connectTimeout);
        printf("  disconnectTimeout: %u\n", g_hlcConfig->disconnectTimeout);
        printf("  ubrMaxManagedNum: %u\n", g_hlcConfig->ubrMaxManagedNum);
        printf("  ubrMaxListenerNum: %u\n", g_hlcConfig->ubrMaxListenerNum);
        printf("  maxConnectNumServerPort: %u\n", g_hlcConfig->maxConnectNumServerPort);
        printf("  shmType: %u\n", g_hlcConfig->shmType);
        printf("  ip: %s\n", g_hlcConfig->ip);
    }

    cJSON *CreateInvalidConfig() {
        cJSON *root = cJSON_CreateObject();
        cJSON *infra = cJSON_CreateObject();
        cJSON *mpa = cJSON_CreateObject();
        cJSON *ubr = cJSON_CreateObject();

        cJSON_AddItemToObject(root, "infra", infra);
        cJSON_AddItemToObject(root, "mpa", mpa);
        cJSON_AddItemToObject(root, "ubr", ubr);

        cJSON_AddNumberToObject(infra, "latency_stat_switch", 0);
        cJSON_AddNumberToObject(infra, "hlc_log_level", 1);

        return root;
    }
};
