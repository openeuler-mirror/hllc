#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

mkdir -p build
mkdir -p output
mkdir -p third_party/gtest/

type=$1

root_dir=$(pwd)

do_build() {
    cd build
    cmake ..
    make -j $(nproc)
}

do_ut() {
    MAKE_GTEST=0
    if [ ! -f "third_party/gtest/googletest.tar.gz" ]; then
        MAKE_GTEST=1
        mkdir -p ${root_dir}/third_party/gtest
    fi

    cd ${root_dir}/build
    cmake .. -DUT=1 -DMAKE_GTEST=${MAKE_GTEST}
    if [ ${MAKE_GTEST} -eq 1 ]; then
        make gtest -j $(nproc)
    fi
    make hlc -j $(nproc)
    make hlc_test -j $(nproc)
    cd ${root_dir}
    ./build/my_pkg_root/bin/hlc_test --gtest_output=xml:test_detail.xml

    lcov -c -d . -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/include/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/local/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "${root_dir}/test/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/12.3.0/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/gtest/*" -o hlc.info --rc lcov_branch_coverage=1
    genhtml --branch-coverage -o result hlc.info --show-details
}

if [ "$type" == "ut" ] ; then
    do_ut
else
    do_build
fi

