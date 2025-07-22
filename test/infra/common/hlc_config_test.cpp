/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
 */

#include "hlc_config_test.h"
 
const char *jsonStr = 
"{\n"
"    \"system\": {\n"
"        \"max_fd\": 1024\n"
"    },"
"    \"infra\": {\n"
"        \"latency_stat_switch\": 1,\n"
"        \"latency_stat_num\": 1024,\n"
"        \"timer_cpu_core\": 10,\n"
"        \"hlc_log_level\": 1,\n"
"        \"stat_printf_switch\": 0,\n"
"        \"stat_printf_cycle\": 5\n"
"    },\n"
"    \"mpa\": {\n"
"        \"hlc_min_port\": 51000,\n"
"        \"hlc_max_port\": 51023,\n"
"        \"send_timeout_ns\": -1,\n"
"        \"recv_timeout_ns\": -1,\n"
"        \"ip\": \"127.0.0.1/24\"\n"
"    },\n"
"    \"ubr\": {\n"
"        \"data_queue_size\": 2,\n"
"        \"tail_update_after_read\": 8,\n"
"        \"flying_io_timeout\": 2,\n"
"        \"event_queue_timer_interval\": 100,\n"
"        \"connect_timeout\": 500,\n"
"        \"disconnect_timeout\": 500,\n"
"        \"ubr_max_managed_num\": 1000,\n"
"        \"ubr_max_listener_num\": 16,\n"
"        \"server_port_max_connect_num\": 16\n"
"    },\n"
"    \"shm\": {\n"
"        \"shm_type\": 0\n"
"    }"
"}";

/* ****************************************************************************
测试用例描述:测试配置文件初始化，配置初始化正常或异常
预期结果:
1. 初始化成功，配置初始化正常
2. 配置文件加载失败，初始化失败
3. 配置项存在异常，初始化失败
**************************************************************************** */
TEST_F(HlcConfigTest, TEST_HLC_CONFIG_INIT) {
    CreateTestConfig("test_config.json", jsonStr);
    cJSON *json = NULL;
    RETURN_CODE ret = HlcConfigInit("test_config.json");
    EXPECT_EQ(HLC_OK, ret);
    EXPECT_STREQ(g_hlcConfig->ip, "127.0.0.1/24");
    EXPECT_EQ(g_hlcConfig->sendTimeout, -1);
    EXPECT_EQ(g_hlcConfig->hlcLogLevel, 1);
    PrintHlcConfig();
    json = NULL;

    EXPECT_EQ(HlcConfigInit("nonexistent.json"), HLC_ERR);
    EXPECT_EQ(json, (void *)NULL);
    cJSON_Delete(json);
}

/* ****************************************************************************
测试用例描述:测试配置文件加载，分别测试文件正常，路径不存在，JSON格式错误
预期结果:
1. 正常JSON文件可以读取
2、路径不存在，读取失败
3、JSON格式错误，读取失败
**************************************************************************** */
TEST_F(HlcConfigTest, TEST_HLC_CONFIG_LOAD) {
    CreateTestConfig("test_config.json", jsonStr);
    cJSON *json = NULL;
    EXPECT_EQ(HlcConfigLoad("test_config.json", &json), HLC_OK);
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
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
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
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "latency_stat_switch"), -1); // 设置为负数

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_OUT_OF_MAX_RANGE) {
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "latency_stat_switch"), 5);

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_PORT_VALIDATE) {
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    cJSON_SetNumberValue(cJSON_GetObjectItem(mpa, "hlc_min_port"), 50024);
    cJSON_SetNumberValue(cJSON_GetObjectItem(mpa, "hlc_max_port"), 50000);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_TIMEOUT_VALIDATE) {
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *ubr = cJSON_GetObjectItem(json, "ubr");
    cJSON_SetNumberValue(cJSON_GetObjectItem(ubr, "event_queue_timer_interval"), 600);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_LOG_LEVEL_VALIDATE) {
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "hlc_log_level"), 5);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_SHM_TYPE_VALIDATE) {
    CreateTestConfig("test_config.json", jsonStr);
    HlcConfigInit("test_config.json");
    cJSON *json = cJSON_Parse(jsonStr);
    cJSON *shm = cJSON_GetObjectItem(json, "shm");
    cJSON_SetNumberValue(cJSON_GetObjectItem(shm, "shm_type"), 5);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->shmType, 0);
    HlcConfigFini();
    cJSON_Delete(json);
}