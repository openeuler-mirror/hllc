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

#include <arpa/inet.h>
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
    EXPECT_EQ(g_hlcConfig->shmType, (uint32_t)SHM_TYPE_IPC);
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

/* ****************************************************************************
以下用例覆盖离散端口（hlc_tcp_port / hlc_udp_port 多区间）：
区间排序合并、越界/逆序校验、未配置随机端口时不写入端口 0、端口映射表边界。
MergePortRanges / BuildPortMappingTable 为静态函数，只能通过 HlcConfigInit 触发，
故需临时改写 config.json，用例结束后恢复现场。
**************************************************************************** */
static void HlcReplaceMpaPortRanges(cJSON *json, const char *key, const char *gridJson)
{
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, key);
    cJSON *grid = cJSON_Parse(gridJson);
    ASSERT_NE(grid, (void *)NULL);
    cJSON_AddItemToObject(mpa, key, grid);
}

/* 单元素子数组表示单端口：[[11111],[11112],[11113]] 合法，
 * 相邻单端口会被合并为一段 [11111,11113] */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_SINGLE_ELEMENT_GRID) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_udp_port", "[[11111],[11112],[11113]]");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    /* 三个相邻单端口合并为一段 */
    ASSERT_EQ(g_hlcConfig->hlcUdpPort.arraySize, 1u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].minPort, 11111u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].maxPort, 11113u);
    /* 三个端口都进入劫持位图与映射表 */
    EXPECT_TRUE(IsPortIntercepted(11111, SOCKET_TYPE_UDP));
    EXPECT_TRUE(IsPortIntercepted(11112, SOCKET_TYPE_UDP));
    EXPECT_TRUE(IsPortIntercepted(11113, SOCKET_TYPE_UDP));
    EXPECT_FALSE(IsPortIntercepted(11114, SOCKET_TYPE_UDP));
    EXPECT_EQ(GetRealPortFromIndex(GetPortOffset(11112)), 11112u);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 不相邻的单端口保持为多段：[[11111],[11113],[11115]] */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_SINGLE_ELEMENT_NON_ADJACENT) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_udp_port", "[[11111],[11113],[11115]]");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    ASSERT_EQ(g_hlcConfig->hlcUdpPort.arraySize, 3u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].minPort, 11111u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].maxPort, 11111u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[1].minPort, 11113u);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[2].minPort, 11115u);
    /* 中间的 11112 不应被劫持 */
    EXPECT_FALSE(IsPortIntercepted(11112, SOCKET_TYPE_UDP));

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 相邻区间应合并为一段 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_MERGE_ADJACENT) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_tcp_port", "[[50000,50010],[50011,50020]]");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arraySize, 1);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort, 50020);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 重叠区间应合并，且乱序输入先排序 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_MERGE_OVERLAP) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_udp_port", "[[50020,50030],[50000,50010],[50005,50025]]");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arraySize, 1);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(g_hlcConfig->hlcUdpPort.arrayList.portArray[0].maxPort, 50030);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 中间有空洞的区间不合并，保持多段 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_NO_MERGE_WITH_GAP) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_tcp_port", "[[50000,50010],[50020,50030]]");
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arraySize, 2);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 50000);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort, 50010);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[1].minPort, 50020);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[1].maxPort, 50030);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 区间逆序（min > max）应校验失败 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_RANGE_REVERSED) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_tcp_port", "[[50020,50010]]");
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

/* 区间越界（低于 MIN_PORT / 高于 MAX_PORT）应校验失败 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_RANGE_OUT_OF_BOUNDS) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcReplaceMpaPortRanges(json, "hlc_udp_port", "[[1,100]]"); // 1 < MIN_PORT(1025)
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

/* 未配置随机端口（{0,0}）时不得把端口 0 计入拦截表 */
TEST_F(HlcConfigTest, TEST_RANDOM_PORT_UNSET_NO_PORT0) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "hlc_random_port");
    int zeroRange[2] = {0, 0};
    cJSON_AddItemToObject(mpa, "hlc_random_port", cJSON_CreateIntArray(zeroRange, 2));
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->randomPort.minPort, 0u);
    EXPECT_EQ(g_hlcConfig->randomPort.maxPort, 0u);
    /* udpTotalPorts 只应包含显式配置的 udp 区间（50000..51023 共 1024 个），不含端口 0 */
    EXPECT_EQ(g_hlcConfig->udpTotalPorts, 1024u);
    EXPECT_EQ(g_hlcConfig->udpPortRevMapping[0], 50000u);
    /* 端口 0 未写入 udp 映射表（初值 0xFFFFFFFF），GetPortOffset 返回 0 */
    EXPECT_EQ(GetPortOffset(0), 0u);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* IsPortIntercepted 边界：端口 0 视为随机端口（默认劫持），越界端口不劫持 */
TEST_F(HlcConfigTest, TEST_PORT_INTERCEPTED_BOUNDARY) {
    ASSERT_EQ(HlcConfigInit(), HLC_OK);

    EXPECT_TRUE(IsPortIntercepted(0, SOCKET_TYPE_TCP));      // 0 表示随机端口，默认劫持
    EXPECT_TRUE(IsPortIntercepted(0, SOCKET_TYPE_UDP));
    EXPECT_FALSE(IsPortIntercepted(MIN_PORT - 1, SOCKET_TYPE_TCP));
    EXPECT_FALSE(IsPortIntercepted(MAX_PORT + 1, SOCKET_TYPE_TCP));
    EXPECT_TRUE(IsPortIntercepted(50000, SOCKET_TYPE_TCP));  // 配置区间内
    EXPECT_TRUE(IsPortIntercepted(51023, SOCKET_TYPE_UDP));  // 区间上界
    EXPECT_FALSE(IsPortIntercepted(51024, SOCKET_TYPE_UDP)); // 区间外
    EXPECT_TRUE(IsPortIntercepted(60000, SOCKET_TYPE_TCP));  // 随机端口区间在 tcp/udp 位图均置位
}

/* 端口映射表正反向转换与越界保护 */
TEST_F(HlcConfigTest, TEST_PORT_MAPPING_ROUND_TRIP) {
    ASSERT_EQ(HlcConfigInit(), HLC_OK);

    uint32_t offset = GetPortOffset(50000);
    EXPECT_EQ(GetRealPortFromIndex(offset), 50000u);

    offset = GetPortOffset(51023);
    EXPECT_EQ(GetRealPortFromIndex(offset), 51023u);

    /* 未配置端口：映射表初值 0xFFFFFFFF >= MAX_PORT，GetPortOffset 返回 0 */
    EXPECT_EQ(GetPortOffset(12345), 0u);
    /* 反向映射越界：索引 >= udpTotalPorts 时返回 0 */
    EXPECT_EQ(GetRealPortFromIndex(g_hlcConfig->udpTotalPorts), 0u);
    EXPECT_EQ(GetRealPortFromIndex(MAX_PORT), 0u);
}

/* ****************************************************************************
以下用例覆盖 dump 配置段解析（ParseDumpConfig 及其子解析）与随机端口校验失败分支。
这些函数为静态函数，只能通过 HlcConfigInit 触发，故临时改写 config.json，结束后恢复。
**************************************************************************** */
static void HlcSetDumpSection(cJSON *json, cJSON *dumpObj)
{
    cJSON_DeleteItemFromObject(json, "dump");
    if (dumpObj != NULL) {
        cJSON_AddItemToObject(json, "dump", dumpObj);
    }
}

/* dump 整段缺失：全部采用默认值，dumpConfigValid 保持 1 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_MISSING_SECTION) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcSetDumpSection(json, NULL);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 1);
    EXPECT_EQ(g_hlcConfig->dumpEnable, 0u);
    EXPECT_EQ(g_hlcConfig->dumpFlushIntervalUs, (uint32_t)DUMP_FLUSH_INTERVAL_DEFAULT_US);
    EXPECT_EQ(g_hlcConfig->dumpMaxFileBytes, (uint32_t)DUMP_MAX_FILE_BYTES_DEFAULT);
    EXPECT_STREQ(g_hlcConfig->dumpPath, DUMP_PATH_DEFAULT);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump 段不是对象：判为非法，dumpConfigValid=0 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_NOT_OBJECT) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    HlcSetDumpSection(json, cJSON_CreateString("invalid"));
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump 使用已废弃配置项：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_OBSOLETE_ITEM) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddNumberToObject(dumpObj, "dump_enable", 1);
    cJSON_AddNumberToObject(dumpObj, "dump_ring_size_bytes", 1048576); // 已废弃
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_enable 非 0/1：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_BAD_ENABLE) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddNumberToObject(dumpObj, "dump_enable", 2);
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_flush_interval_us 非正：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_BAD_FLUSH_INTERVAL) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddNumberToObject(dumpObj, "dump_flush_interval_us", 0);
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_max_file_bytes 小于最小值：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_SMALL_MAX_FILE_BYTES) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddNumberToObject(dumpObj, "dump_max_file_bytes", DUMP_MAX_FILE_MIN_BYTES - 1);
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_cpu_cores 非数组：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_BAD_CPU_CORES_TYPE) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddStringToObject(dumpObj, "dump_cpu_cores", "invalid");
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_cpu_cores 含非法核编号：判为非法 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_BAD_CPU_CORE_VALUE) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    int cores[1] = {-1}; // 负数核编号非法
    cJSON_AddItemToObject(dumpObj, "dump_cpu_cores", cJSON_CreateIntArray(cores, 1));
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_cpu_cores 合法：解析出核列表 */
TEST_F(HlcConfigTest, TEST_DUMP_CONFIG_VALID_CPU_CORES) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    int cores[2] = {1, 2};
    cJSON_AddItemToObject(dumpObj, "dump_cpu_cores", cJSON_CreateIntArray(cores, 2));
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 1);
    ASSERT_EQ(g_hlcConfig->dumpCpuCores.arraySize, 2u);
    EXPECT_EQ(g_hlcConfig->dumpCpuCores.arrayList.intArray[0], 1u);
    EXPECT_EQ(g_hlcConfig->dumpCpuCores.arrayList.intArray[1], 2u);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_path 合法字符串：解析生效，dumpPath 写入配置且 dumpConfigValid 保持 1 */
TEST_F(HlcConfigTest, TEST_DUMP_PATH_VALID_STRING) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddStringToObject(dumpObj, "dump_path", "/var/log/hlc_dump");
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 1);
    EXPECT_STREQ(g_hlcConfig->dumpPath, "/var/log/hlc_dump");

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_path 类型错误（数字）：判为非法，dumpConfigValid=0 */
TEST_F(HlcConfigTest, TEST_DUMP_PATH_TYPE_ERROR) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddNumberToObject(dumpObj, "dump_path", 123);
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);
    EXPECT_STREQ(g_hlcConfig->dumpPath, DUMP_PATH_DEFAULT);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_path 空串：判为非法，dumpConfigValid=0 */
TEST_F(HlcConfigTest, TEST_DUMP_PATH_EMPTY_STRING) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddStringToObject(dumpObj, "dump_path", "");
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);
    EXPECT_STREQ(g_hlcConfig->dumpPath, DUMP_PATH_DEFAULT);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* dump_path 超长（长度 == MAX_FILE_PATH_LEN，须严格小于）：判为非法，dumpConfigValid=0 */
TEST_F(HlcConfigTest, TEST_DUMP_PATH_TOO_LONG) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);
    std::string longPath(MAX_FILE_PATH_LEN, 'a');

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dumpObj = cJSON_CreateObject();
    cJSON_AddStringToObject(dumpObj, "dump_path", longPath.c_str());
    HlcSetDumpSection(json, dumpObj);
    char *out = cJSON_Print(json);
    ASSERT_NE(out, (void *)NULL);
    HlcWriteFileContent(HLC_CONFIG_PATH, out);
    free(out);
    cJSON_Delete(json);

    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);
    EXPECT_STREQ(g_hlcConfig->dumpPath, DUMP_PATH_DEFAULT);

    HlcWriteFileContent(HLC_CONFIG_PATH, origin);
    HlcConfigFini();
    ASSERT_EQ(HlcConfigInit(), HLC_OK);
}

/* 随机端口区间越界：校验失败 */
TEST_F(HlcConfigTest, TEST_RANDOM_PORT_OUT_OF_BOUNDS) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "hlc_random_port");
    int rp[2] = {1, 100}; // 低于 MIN_PORT
    cJSON_AddItemToObject(mpa, "hlc_random_port", cJSON_CreateIntArray(rp, 2));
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

/* 随机端口 min > max：校验失败 */
TEST_F(HlcConfigTest, TEST_RANDOM_PORT_MIN_GT_MAX) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "hlc_random_port");
    int rp[2] = {61023, 60000};
    cJSON_AddItemToObject(mpa, "hlc_random_port", cJSON_CreateIntArray(rp, 2));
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

/* 随机端口与 tcp 拦截区间重叠：校验失败 */
TEST_F(HlcConfigTest, TEST_RANDOM_PORT_OVERLAP_TCP) {
    std::string origin = HlcReadFileContent(HLC_CONFIG_PATH);

    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_DeleteItemFromObject(mpa, "hlc_random_port");
    int rp[2] = {50000, 50500}; // 与 hlc_tcp_port [50000,51023] 重叠
    cJSON_AddItemToObject(mpa, "hlc_random_port", cJSON_CreateIntArray(rp, 2));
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

/* 用例：字符串数组配置项（white_list/black_list）正常解析 */
TEST_F(HlcConfigTest, TEST_STRING_ARRAY_VALID) {
    ArrayConfig ipList = {0};
    ConfigItem configItem = {"white_list", "mpa", HLC_CONFIG_TYPE_STRING_ARRAY, &ipList, 0, 0, IP_MAX_SIZE, NULL};

    const char *jsonString = "{\"mpa\": {\"white_list\": [\"10.0.0.1\", \"10.0.0.2\"]}}";
    cJSON *json = cJSON_Parse(jsonString);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_OK);
    ASSERT_EQ(ipList.arraySize, 2u);
    EXPECT_STREQ(ipList.arrayList.ipArray[0].ip, "10.0.0.1");
    EXPECT_STREQ(ipList.arrayList.ipArray[1].ip, "10.0.0.2");
    EXPECT_EQ(ipList.arrayList.ipArray[0].addr.s_addr, inet_addr("10.0.0.1"));
    FREE_PTR(ipList.arrayList.ipArray);
    cJSON_Delete(json);
}

/* 用例：字符串数组元素类型错误或 IP 非法时解析失败 */
TEST_F(HlcConfigTest, TEST_STRING_ARRAY_INVALID) {
    ArrayConfig ipList = {0};
    ConfigItem configItem = {"white_list", "mpa", HLC_CONFIG_TYPE_STRING_ARRAY, &ipList, 0, 0, IP_MAX_SIZE, NULL};

    const char *jsonString1 = "{\"mpa\": {\"white_list\": [123]}}";
    cJSON *json = cJSON_Parse(jsonString1);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);

    const char *jsonString2 = "{\"mpa\": {\"white_list\": \"10.0.0.1\"}}";
    json = cJSON_Parse(jsonString2);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);

    const char *jsonString3 = "{\"mpa\": {\"white_list\": [\"not_an_ip\"]}}";
    json = cJSON_Parse(jsonString3);
    EXPECT_EQ(ProcessConfigItem(&configItem, &json), HLC_ERR);
    cJSON_Delete(json);
}

/* 用例：离散端口网格乱序/相邻时，BuildPortMappingTable 中的合并结果正确 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_MERGE_UNSORTED) {
    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);

    /* 乱序输入：排序后 [50000,50050] 与 [50051,50060] 相邻合并，[55000,55100] 独立。
     * 独立区间避开 hlc_random_port(60000-61023)，否则随机端口与 TCP 端口重叠会被校验拒绝 */
    cJSON *ports = cJSON_Parse("[[55000,55100],[50000,50050],[50051,50060]]");
    ASSERT_NE(ports, (void *)NULL);
    cJSON_ReplaceItemInObject(mpa, "hlc_tcp_port", ports);
    cJSON *udpPorts = cJSON_Parse("[[50000,51023]]");
    cJSON_ReplaceItemInObject(mpa, "hlc_udp_port", udpPorts);

    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    ASSERT_EQ(g_hlcConfig->hlcTcpPort.arraySize, 2u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 50000u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort, 50060u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[1].minPort, 55000u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[1].maxPort, 55100u);
    cJSON_Delete(json);
}

/* 用例：单个区间时合并逻辑直接返回，区间保持不变 */
TEST_F(HlcConfigTest, TEST_DISCRETE_PORT_MERGE_SINGLE) {
    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);

    cJSON *ports = cJSON_Parse("[[50000,51023]]");
    cJSON_ReplaceItemInObject(mpa, "hlc_tcp_port", ports);

    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    ASSERT_EQ(g_hlcConfig->hlcTcpPort.arraySize, 1u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].minPort, 50000u);
    EXPECT_EQ(g_hlcConfig->hlcTcpPort.arrayList.portArray[0].maxPort, 51023u);
    cJSON_Delete(json);
}

/* 用例：ParseDumpCpuCores 非数组与非法元素置 dumpConfigValid=0，合法数组正常写入 */
TEST_F(HlcConfigTest, TEST_DUMP_CPU_CORES_PARSE) {
    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);
    cJSON *dump = cJSON_GetObjectItem(json, "dump");
    ASSERT_NE(dump, (void *)NULL);

    /* 非数组：整体诊断配置置为非法 */
    cJSON_ReplaceItemInObject(dump, "dump_cpu_cores", cJSON_CreateString("bad"));
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    /* 元素为负数：同样置为非法 */
    cJSON *cores = cJSON_CreateArray();
    cJSON_AddItemToArray(cores, cJSON_CreateNumber(-1));
    cJSON_ReplaceItemInObject(dump, "dump_cpu_cores", cores);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 0);

    /* 合法数组：写入配置且诊断配置有效 */
    cores = cJSON_CreateArray();
    cJSON_AddItemToArray(cores, cJSON_CreateNumber(0));
    cJSON_AddItemToArray(cores, cJSON_CreateNumber(2));
    cJSON_ReplaceItemInObject(dump, "dump_cpu_cores", cores);
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->dumpConfigValid, 1);
    ASSERT_EQ(g_hlcConfig->dumpCpuCores.arraySize, 2u);
    EXPECT_EQ(g_hlcConfig->dumpCpuCores.arrayList.intArray[0], 0u);
    EXPECT_EQ(g_hlcConfig->dumpCpuCores.arrayList.intArray[1], 2u);
    cJSON_Delete(json);
}

/* 用例：日志级别、端口区间、shm 类型的校验失败分支（经 HlcConfigParse 走真实配置项） */
TEST_F(HlcConfigTest, TEST_VALIDATOR_ERROR_BRANCHES) {
    cJSON *json = NULL;
    ASSERT_EQ(HlcConfigLoad(HLC_CONFIG_PATH, &json), HLC_OK);

    /* hlc_log_level 超出 [HLC_LOG_INFO_LEVEL, HLC_LOG_NONE_LEVEL] */
    cJSON *infra = cJSON_GetObjectItem(json, "infra");
    ASSERT_NE(infra, (void *)NULL);
    cJSON_ReplaceItemInObject(infra, "hlc_log_level", cJSON_CreateNumber(HLC_LOG_NONE_LEVEL + 1));
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);

    /* hlc_tcp_port minPort > maxPort */
    cJSON *mpa = cJSON_GetObjectItem(json, "mpa");
    ASSERT_NE(mpa, (void *)NULL);
    cJSON_ReplaceItemInObject(infra, "hlc_log_level", cJSON_CreateNumber(0));
    cJSON_ReplaceItemInObject(mpa, "hlc_tcp_port", cJSON_Parse("[[50001,50000]]"));
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);

    /* hlc_tcp_port 端口低于 MIN_PORT */
    cJSON_ReplaceItemInObject(mpa, "hlc_tcp_port", cJSON_Parse("[[1,50000]]"));
    EXPECT_EQ(HlcConfigParse(&json), HLC_ERR);

    /* shm_type 非法：校验器只告警并回退为 SHM_TYPE_IPC，不使整体解析失败 */
    cJSON *shm = cJSON_GetObjectItem(json, "shm");
    ASSERT_NE(shm, (void *)NULL);
    cJSON_ReplaceItemInObject(mpa, "hlc_tcp_port", cJSON_Parse("[[50000,51023]]"));
    cJSON_ReplaceItemInObject(shm, "shm_type", cJSON_CreateNumber(99));
    EXPECT_EQ(HlcConfigParse(&json), HLC_OK);
    EXPECT_EQ(g_hlcConfig->shmType, (uint32_t)SHM_TYPE_IPC);

    cJSON_Delete(json);
}
