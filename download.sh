#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

cd "$(dirname "$0")"
root_dir=$(pwd)
echo "root dir: ${root_dir}"

download() {
    local repo_name=$1
    local repo_url=$2
    local target_dir="${root_dir}/third_party/${repo_name}"
    
    if [ -d "${target_dir}" ]; then
        echo "The ${repo_name} directory already exists. Please delete it first if you want to download."
    else
        cd ${root_dir}/third_party/
        git clone ${repo_url} ${repo_name}
    fi
}


download "googletest" "https://szv-open.codehub.huawei.com/OpenSourceCenter/google/googletest.git"
download "securec" "https://codehub-dg-y.huawei.com/hwsecurec_group/huawei_secure_c.git"
download "cJSON" "https://szv-open.codehub.huawei.com/OpenSourceCenter/DaveGamble/cJSON.git"
download "secodefuzz" "https://szv-open.codehub.huawei.com/innersource/Fuzz/secodefuzz.git"
