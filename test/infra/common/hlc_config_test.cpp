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
    EXPECT_EQ(g_hlcConfig->hlcLogLevel, 0);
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
    HlcConfigInit();
    PrintHlcConfig();
    cJSON *json = NULL;
    FREE_PTR(g_hlcConfig->tcpPortBitmap);
    FREE_PTR(g_hlcConfig->udpPortBitmap);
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
    HlcConfigInit();
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "stat_printf_switch"), 10255);

    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_PORT_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    HlcConfigInit();
    cJSON *randomPort = cJSON_GetObjectItem(mpa, "hlc_random_port");
    cJSON_ReplaceItemInArray(randomPort, 0, cJSON_CreateNumber(51023));
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_TIMEOUT_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *ubr = cJSON_GetObjectItem(json, "ubr");
    cJSON_SetNumberValue(cJSON_GetObjectItem(ubr, "event_queue_timer_interval"), 10000);
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_LOG_LEVEL_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    cJSON_SetNumberValue(cJSON_GetObjectItem(infra, "hlc_log_level"), 5);
    HlcConfigInit();
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_SHM_TYPE_VALIDATE) {
    cJSON *json = NULL;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    cJSON *shm = cJSON_GetObjectItem(json, "shm");
    cJSON_SetNumberValue(cJSON_GetObjectItem(shm, "shm_type"), 5);
    FREE_PTR(g_hlcConfig->tcpPortBitmap);
    FREE_PTR(g_hlcConfig->udpPortBitmap);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->shmType, 0);
    HlcConfigFini();
    cJSON_Delete(json);
    HlcConfigInit();
}

TEST_F(HlcConfigTest, TEST_ARRAY_ITEM_VALIDATE) {
    int *intArray = NULL;
    ConfigItem configItem = {"test_array", "infra", HLC_CONFIG_TYPE_INT_ARRAY, &intArray, 0, 128, 0, NULL};
    const char *jsonString = "{\"infra\": {\"test_array\":[1,2,3]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    EXPECT_NE(intArray, nullptr);
    EXPECT_EQ(intArray[0], 1);
    EXPECT_EQ(intArray[1], 2);
    EXPECT_EQ(intArray[2], 3);
    const char *jsonString1 = "{\"infra\": {\"test_array\":[]}}";
    json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);

    ConfigItem configItem1 = {"test_array", "infra", HLC_CONFIG_TYPE_INT_ARRAY, &intArray, 0, 0, 0, NULL};
    const char *jsonString2 = "{\"infra\": {\"test_array\":[-1,2,129]}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem1, &json), HLC_OK);
    EXPECT_NE(intArray, nullptr);
    EXPECT_EQ(intArray[0], -1);
    EXPECT_EQ(intArray[1], 2);
    EXPECT_EQ(intArray[2], 129);

    FREE_PTR(intArray);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_ARRAY_ITEM_VALIDATE_FAIL) {
    int *intArray = NULL;
    ConfigItem configItem = {"test_array", "infra", HLC_CONFIG_TYPE_INT_ARRAY, &intArray, 0, 128, 0, NULL};
    const char *jsonString = "{\"infra\": {\"test_array\":[1,2,\"ss\"]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    const char *jsonString1 = "{\"infra\": {\"test_array\":[129,2,3]}}";
    json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    const char *jsonString2 = "{\"infra\": {\"test_array\":[-1,2,3]}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    FREE_PTR(intArray);
    cJSON_Delete(json);
}

/* ****************************************************************************
以下用例用于覆盖 HlcConfigRelatedCheck / PortRelatedCheck / LoadNicType / LoadYusPath
的失败分支。这些函数为静态函数，只能通过 HlcConfigInit 触发，
故需临时修改配置文件 config.json 或设置环境变量，测试后恢复现场。
**************************************************************************** */
static std::string HlcReadFileContent(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return "";
    }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string content;
    if (len > 0) {
        content.resize((size_t)len);
        (void)fread(&content[0], 1, (size_t)len, f);
    }
    fclose(f);
    return content;
}

static void HlcWriteFileContent(const char *path, const std::string &content)
{
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        return;
    }
    fwrite(content.c_str(), 1, content.size(), f);
    fclose(f);
}

TEST_F(HlcConfigTest, TEST_REUSE_PORTS_OUT_OF_RANGE) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    ASSERT_NE(json, (void *)NULL);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    int portArr[1] = {20000}; // 在[MIN_PORT, MAX_PORT]内，但不在[hlcMinPort, hlcMaxPort]内
    cJSON_DeleteItemFromObject(mpa, "reuse_ports");
    cJSON_AddItemToObject(mpa, "reuse_ports", cJSON_CreateIntArray(portArr, 1));
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_MIN_IP_GT_MAX_IP) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    ASSERT_NE(json, (void *)NULL);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "min_remote_ip");
    cJSON_AddStringToObject(mpa, "min_remote_ip", "192.168.1.1");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_MIN_MULTICAST_IP_GT_MAX) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    ASSERT_NE(json, (void *)NULL);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "min_remote_multicast_ip");
    cJSON_AddStringToObject(mpa, "min_remote_multicast_ip", "239.0.0.1");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_IP_NOT_IN_REMOTE_RANGE) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    ASSERT_NE(json, (void *)NULL);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "ip");
    cJSON_AddStringToObject(mpa, "ip", "192.168.1.1");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_UNKNOWN_NIC_TYPE) {
    EXPECT_EQ(setenv("HLC_NIC_TYPE", "unknown_type", 1), 0);
    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);
    EXPECT_EQ(unsetenv("HLC_NIC_TYPE"), 0);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_INVALID_YUS_PATH) {
    EXPECT_EQ(setenv("HLC_NIC_TYPE", "yusur", 1), 0);
    EXPECT_EQ(setenv("HLC_LOAD_YUS_PATH", "/nonexistent/hlc/libinstanta.so", 1), 0);
    HlcConfigFini();
    EXPECT_EQ(HlcConfigInit(), HLC_ERR);
    EXPECT_EQ(g_hlcConfig, (void *)NULL);
    EXPECT_EQ(unsetenv("HLC_LOAD_YUS_PATH"), 0);
    EXPECT_EQ(unsetenv("HLC_NIC_TYPE"), 0);
    EXPECT_EQ(HlcConfigInit(), HLC_OK);
}

TEST_F(HlcConfigTest, TEST_CONFIG_TYPE_ERROR) {
    int *intArray = NULL;
    ConfigItem configItem = {"test_array", "infra", HLC_CONFIG_TYPE_UINT32, &intArray, 0, 128, 0, NULL};
    const char *jsonString = "{\"infra\": {\"test_array\":[1,2,\"ss\"]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);

    ConfigItem configItem1 = {"test_array", "infra", HLC_CONFIG_TYPE_INT, &intArray, 0, 128, 0, NULL};
    EXPECT_EQ(ProcessConfigItem(&configItem1, &json), HLC_ERR);

    ConfigItem configItem2 = {"test_array", "infra", HLC_CONFIG_TYPE_STRING, &intArray, 0, 128, 0, NULL};
    EXPECT_EQ(ProcessConfigItem(&configItem2, &json), HLC_ERR);

    ConfigItem configItem3 = {"test_array", "infra", HLC_CONFIG_TYPE_INT_ARRAY, &intArray, 0, 128, 0, NULL};
    const char *jsonString1 = "{\"infra\": {\"test_array\": 1}}";
    json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem3, &json), HLC_ERR);

    ConfigItem configItem4 = {"test_array", "infr", HLC_CONFIG_TYPE_INT_ARRAY, &intArray, 0, 128, 0, NULL};
    EXPECT_EQ(ProcessConfigItem(&configItem4, &json), HLC_ERR);

    FREE_PTR(intArray);
    cJSON_Delete(json);
}

TEST_F(HlcConfigTest, TEST_PORT_RANGE_ARRAY_CONFIG) {
    cJSON *json = NULL;
    HlcConfigInit();
    HlcConfigLoad(HLC_CONFIG_PATH, &json);
    
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arraySize, 1);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort, 51023);
    
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arraySize, 1);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].maxPort, 51023);
    
    EXPECT_EQ(g_hlcConfig->randomPort.minPort, 60000);
    EXPECT_EQ(g_hlcConfig->randomPort.maxPort, 61023);
    
    cJSON_Delete(json);
}
 
TEST_F(HlcConfigTest, TEST_PORT_RANGE_SINGLE_ELEMENT) {
    PortRange portRange = {0, 0};
    ConfigItem configItem = {"test_port", "mpa", HLC_CONFIG_TYPE_PORT_RANGE, &portRange, 0, 0, 0, NULL};
    
    const char *jsonString1 = "{\"mpa\": {\"test_port\": [50000]}}";
    cJSON *json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    EXPECT_EQ(portRange.minPort, 50000);
    EXPECT_EQ(portRange.maxPort, 50000);
    cJSON_Delete(json);
    
    portRange.minPort = 0;
    portRange.maxPort = 0;
    const char *jsonString2 = "{\"mpa\": {\"test_port\": [50000, 51023]}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    EXPECT_EQ(portRange.minPort, 50000);
    EXPECT_EQ(portRange.maxPort, 51023);
    cJSON_Delete(json);
}
 
TEST_F(HlcConfigTest, TEST_PORT_RANGE_INVALID) {
    PortRange portRange = {0, 0};
    ConfigItem configItem = {"test_port", "mpa", HLC_CONFIG_TYPE_PORT_RANGE, &portRange, 0, 0, 0, NULL};
    
    const char *jsonString1 = "{\"mpa\": {\"test_port\": [50000, 51023, 60000]}}";
    cJSON *json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);
    
    const char *jsonString2 = "{\"mpa\": {\"test_port\": \"invalid\"}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);
}
 
TEST_F(HlcConfigTest, TEST_INT_GRID_SINGLE_ELEMENT) {
    ArrayConfig arrayConfig = {0};
    ConfigItem configItem = {"test_grid", "mpa", HLC_CONFIG_TYPE_INT_GRID, &arrayConfig, 0, 0, 0, NULL};
    
    const char *jsonString = "{\"mpa\": {\"test_grid\": [[50000]]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    EXPECT_EQ(arrayConfig.arraySize, 1);
    EXPECT_EQ(arrayConfig.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(arrayConfig.arrayList.portArray[0].maxPort, 50000);
    FREE_PTR(arrayConfig.arrayList.portArray);
    cJSON_Delete(json);
}
 
TEST_F(HlcConfigTest, TEST_INT_GRID_MULTI_RANGE) {
    ArrayConfig arrayConfig = {0};
    ConfigItem configItem = {"test_grid", "mpa", HLC_CONFIG_TYPE_INT_GRID, &arrayConfig, 0, 0, 0, NULL};
    
    const char *jsonString = "{\"mpa\": {\"test_grid\": [[50000, 50010], [50020, 50030]]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    EXPECT_EQ(arrayConfig.arraySize, 2);
    EXPECT_EQ(arrayConfig.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(arrayConfig.arrayList.portArray[0].maxPort, 50010);
    EXPECT_EQ(arrayConfig.arrayList.portArray[1].minPort, 50020);
    EXPECT_EQ(arrayConfig.arrayList.portArray[1].maxPort, 50030);
    FREE_PTR(arrayConfig.arrayList.portArray);
    cJSON_Delete(json);
}
 
TEST_F(HlcConfigTest, TEST_INT_GRID_INVALID) {
    ArrayConfig arrayConfig = {0};
    ConfigItem configItem = {"test_grid", "mpa", HLC_CONFIG_TYPE_INT_GRID, &arrayConfig, 0, 0, 0, NULL};
    
    const char *jsonString1 = "{\"mpa\": {\"test_grid\": [[50000, 51023, 60000]]}}";
    cJSON *json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);
    
    const char *jsonString2 = "{\"mpa\": {\"test_grid\": [50000]}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);
}