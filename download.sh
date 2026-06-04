#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

cd "$(dirname "$0")"
root_dir=$(pwd)
echo "root dir: ${root_dir}"

download_gtest() {
    cd ${root_dir}/third_party/
    gtest_url=https://szv-open.codehub.huawei.com/OpenSourceCenter/google/googletest.git
    git clone ${gtest_url} googletest
}

download_securec() {
    cd ${root_dir}/third_party/
    securec_url=https://codehub-dg-y.huawei.com/hwsecurec_group/huawei_secure_c.git
    git clone ${securec_url} securec
}

download_cjson() {
    cd ${root_dir}/third_party/
    cjson_url=https://szv-open.codehub.huawei.com/OpenSourceCenter/DaveGamble/cJSON.git
    git clone ${cjson_url} cJSON
}


download_gtest
download_securec
download_cjson