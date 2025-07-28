/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "hlc_config_test.h"

/* ****************************************************************************
测试用例描述:测试配置文件初始化，配置初始化正常或异常
预期结果:
1. 初始化成功，配置初始化正常
2. 配置文件加载失败，初始化失败
3. 配置项存在异常，初始化失败
**************************************************************************** */
TEST_F(HlcConfigTest, TEST_HLC_CONFIG_INIT) {
    RETURN_CODE ret = HlcConfigInit();
    EXPECT_EQ(HLC_OK, ret);
    EXPECT_STREQ(g_hlcConfig->ip, "127.0.0.1");
    EXPECT_EQ(g_hlcConfig->sendTimeout, -1);
    EXPECT_EQ(g_hlcConfig->hlcLogLevel, 1);
}

TEST_F(HlcConfigTest, TEST_HLC_CONFIG_LOAD_FAIL) {
    RETURN_CODE ret = HlcConfigInit();
    char configPath[] = "nonexistent.json";
    g_hlcConfigPath = configPath;
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
}

TEST_F(HlcConfigTest, TEST_HLC_CONFIG_PARSE_FAIL) {
    const char *invalidJson = "{ \"invalid\": \"json\" }";
    CreateTestConfig("test_config.json", invalidJson);
    char configPath[] = "test_config.json";
    g_hlcConfigPath = configPath;
    RETURN_CODE ret = HlcConfigInit();
    EXPECT_EQ(HLC_ERR, ret);
}
/* ****************************************************************************
测试用例描述:测试配置文件加载，分别测试文件正常，路径不存在，JSON格式错误
预期结果:
1. 正常JSON文件可以读取
2、路径不存在，读取失败
3、JSON格式错误，读取失败
**************************************************************************** */
TEST_F(HlcConfigTest, TEST_HLC_CONFIG_LOAD) {

    cJSON *json = NULL;
    EXPECT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    EXPECT_NE(json, (void *)NULL);
    json = NULL;

    EXPECT_EQ(HlcConfigLoad("nonexistent.json", &json), HLC_ERR);
    EXPECT_EQ(json, (void *)NULL);

    // 创建一个无效的JSON文件
    const char *invalidJson = "{ invalid: json }";
    CreateTestConfig("test_config.json", invalidJson);
    EXPECT_EQ(HlcConfigLoad("test_config.json", &json), HLC_ERR);
    EXPECT_EQ(json, (void *)NULL);
    cJSON_Delete(json);
}

/* ****************************************************************************
测试用例描述:配置项校验
预期结果:
1. 正常JSON文件可以读取
2、路径不存在，读取失败
3、JSON格式错误，读取失败
**************************************************************************** */
TEST_F(HlcConfigTest, TEST_PARSE_SUCCESS) {
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    PrintHlcConfig();
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_MISSING_ITEM) {
    cJSON *json = CreateInvalidConfig();
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_INVALID_TYPE) {
    cJSON *json = cJSON_CreateObject();
    cJSON *infra = cJSON_CreateObject();
    cJSON_AddItemToObject(json, "infra", infra);
    cJSON_AddStringToObject(infra, "latency_stat_switch", "invalid"); // 故意设置为字符串类型

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_OUT_OF_MIN_RANGE) {
    cJSON *json = NULL;
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "latency_stat_num"), -1); // 设置为负数

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_OUT_OF_MAX_RANGE) {
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "stat_printf_switch"), 10255);

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_PORT_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    cJSON_SetNumberValue(cJSON_GetObjectItem(mpa, "hlc_min_port"), 50024);
    cJSON_SetNumberValue(cJSON_GetObjectItem(mpa, "hlc_max_port"), 50000);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_TIMEOUT_VALIDATE) {
    cJSON *json = NULL;
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *ubr = cJSON_GetObjectItem(json, "ubr");
    cJSON_SetNumberValue(cJSON_GetObjectItem(ubr, "event_queue_timer_interval"), 600);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_LOG_LEVEL_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "hlc_log_level"), 5);
    char configPath[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = configPath;
    HlcConfigInit();
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_SHM_TYPE_VALIDATE) {
    cJSON *json = NULL;
    char path[] = HLC_CONFIG_PATH;
    g_hlcConfigPath = path;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *shm = cJSON_GetObjectItem(json, "shm");
    cJSON_SetNumberValue(cJSON_GetObjectItem(shm, "shm_type"), 5);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->shmType, 0);
    HlcConfigFini();
    cJSON_Delete(json);
    char configPath[] = "test_config.json";
    g_hlcConfigPath = configPath;
    HlcConfigInit();
}