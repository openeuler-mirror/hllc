#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

type=release
pmu=disable
rpm=norpm
for arg in "$@"
do
    if [ "${arg}" == "pmu" ] || [ "${arg}" == "PMU" ] ; then
        pmu="enable"
    elif [ "${arg}" == "rpm" ] || [ "${arg}" == "RPM" ] ; then
        rpm="rpm"
    else
        type=${arg}
    fi
done

if [ ${pmu} == "enable" ] ; then
    pmuopt="-DPMU_ENABLE=1"
fi

rm -rf build
mkdir -p build
mkdir -p output

cd `dirname $0`
root_dir=$(pwd)
echo "root dir: ${root_dir}"
gtest_dir=${root_dir}/third_party/gtest/
zlog_dir=${root_dir}/third_party/zlog/
securec_dir=${root_dir}/third_party/securec/
cjson_dir=${root_dir}/third_party/cjson/
mkdir -p ${gtest_dir}
mkdir -p ${zlog_dir}
mkdir -p ${cjson_dir}

make_zlog() {
    if [[ ! -e "${zlog_dir}/include" ]]; then
        cd ${zlog_dir}/zlog-1.2.18
        make -j $(nproc)
        unset LIBRARY_PATH
        make PREFIX=${zlog_dir} install
        cd -
    fi
}

make_gtest() {
    if [[ ! -e "${gtest_dir}/usr" ]]; then
        make gtest -j $(nproc)
        make install DESTDIR=${gtest_dir}
    fi
}

make_securec() {
    if [[ ! -e "${securec_dir}/lib" ]]; then
        cd ${securec_dir}/src
        make
        cd -
    fi
}

make_env() {
    make_zlog
    make_securec
    if [ "$1" == "ut" ] ; then
        make_gtest
    fi
}

do_pmu_build() {
    cd ${root_dir}/driver
    make
    mkdir -p ${root_dir}/output/driver
    cp -f *.ko ${root_dir}/output/driver
    make clean
    cd ${root_dir}
}

do_build_debug() {
    cd ${root_dir}/build
    cmake .. ${pmuopt} -DCMAKE_BUILD_TYPE=Debug
    make_env
    make -j $(nproc)
    cd ../package
    if [ "$1" == "rpm" ] ; then
        sh hlc_pack.sh debug
    fi
}

do_build_release() {
    cd ${root_dir}/build
    cmake .. ${pmuopt} -DCMAKE_BUILD_TYPE=Release
    make_env
    make -j $(nproc)
    cd ../package
    if [ "$1" == "rpm" ] ; then
        sh hlc_pack.sh
    fi
}

do_build_nolat() {
    # build no-lat version rpm
    cd ${root_dir}/build
    cmake .. ${pmuopt} -DCMAKE_BUILD_TYPE=Release -DLATENCY_DISABLE=1
    make_env
    make -j $(nproc)
    cd ../package
    if [ "$1" == "rpm" ] ; then
        sh hlc_pack.sh nolat
    fi
}

do_build() {
    do_pmu_build
    cd build
    if [ "${type}" == "all" ] || [ "${type}" == "ALL" ] ; then
        echo "Building Debug Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_debug ${rpm}

        echo "Building No-latency Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_nolat ${rpm}

        echo "Building Release Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_release ${rpm}
    elif [ "${type}" == "debug" ] || [ "${type}" == "DEBUG" ] ; then
        do_build_debug
    elif [ "${type}" == "nolat" ] || [ "${type}" == "NOLAT" ] ; then
        do_build_nolat
    else
        do_build_release
    fi
}

do_ut() {
    do_pmu_build
    cd build
    cmake .. ${pmuopt} -DCMAKE_BUILD_TYPE=Debug -DUT=1
    make_env "ut"
    make -j $(nproc)

    cd ${root_dir}
    ./build/my_pkg_root/bin/hlc_test --gtest_output=xml:test_detail.xml

    lcov -c -d . -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/include/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/local/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "${root_dir}/test/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/12.3.0/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/gtest/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/cjson/*" -o hlc.info --rc lcov_branch_coverage=1
    genhtml --branch-coverage -o result hlc.info --show-details
    mv test_detail.xml result/
}

if [ "$type" == "ut" ] ; then
    do_ut
else
    do_build
fi

