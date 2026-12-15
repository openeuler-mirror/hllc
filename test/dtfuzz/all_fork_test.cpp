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

/* fork 拦截器的“未初始化透传”路径：不调用 HlcInit，任何机器都能跑。
 * 该用例放在 fixture 之前，保证先于 HlcInit 执行。 */
TEST(AllForkTest, ALL_FORK_PASSTHROUGH_DTFUZZ) {
    /* 该用例必须在 HlcInit 之前执行；若因链接顺序已被初始化，跳过而不是走 HLC fork 生命周期。 */
    if (g_hlcConfig != NULL) {
        GTEST_SKIP() << "HLC already initialized; passthrough fork path requires uninitialized state.";
    }
    char corpusPath[] = "./corpus/all_fork_passthrough";
    DT_Enable_Leak_Check(0, 0);
    DT_FUZZ_START(0, FUZZ_TIMES_FORK, corpusPath, 0)
    {
        pid_t pid = fork();
        if (pid == 0) {
            _exit(0);
        }
        if (pid > 0) {
            int status = 0;
            (void)waitpid(pid, &status, 0);
        }
    }
    DT_FUZZ_END()
}

TEST_F(DtfuzzAllInterceptTest, ALL_FORK_DTFUZZ) {
    /* HLC 初始化后的 fork 生命周期依赖 UB 硬件；无 UB 设备时跳过，
     * 避免在构建机上卡死在 ubsmem fork 路径。 */
    if (access("/dev/ubsm", F_OK) != 0 && access("/dev/ub", F_OK) != 0) {
        GTEST_SKIP() << "No UB device, skip HLC fork lifecycle fuzz.";
    }
    char corpusPath[] = "./corpus/all_fork";
    DT_FUZZ_START(0, FUZZ_TIMES_FORK, corpusPath, 0)
    {
        pid_t pid = fork();
        if (pid == 0) {
            _exit(0);
        }
        if (pid > 0) {
            int status = 0;
            (void)waitpid(pid, &status, 0);
        }
    }
    DT_FUZZ_END()
}

