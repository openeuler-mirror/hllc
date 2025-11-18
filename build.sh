#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

ut=no
type=release
pmu=disable
ls64=no
rpm=norpm
rack_type=old
for arg in "$@"
do
    if [ "${arg^^}" == "PMU" ] ; then
        pmu="enable"
    elif [ "${arg^^}" == "RPM" ] ; then
        rpm="rpm"
    elif [ "${arg^^}" == "NEWRACK" ] ; then
        rack_type="new"
    elif [ "${arg^^}" == "LS64" ] ; then
        ls64="yes"
    elif [ "${arg^^}" == "UT" ] ; then
        ut="yes"
    else
        type=${arg}
    fi
done

opt=""
if [ ${pmu} == "enable" ] ; then
    opt="${opt} -DPMU_ENABLE=1"
fi
if [ ${rack_type} == "new" ] ; then
    opt="${opt} -DNEW_RACK_SHM=1"
fi

rm -rf build
rm -rf hlc/hlc_test.log
mkdir -p build
mkdir -p output

cd `dirname $0`
root_dir=$(pwd)
echo "root dir: ${root_dir}"
gtest_dir=${root_dir}/third_party/gtest/
securec_dir=${root_dir}/third_party/securec/
cjson_dir=${root_dir}/third_party/cjson/
uthash_dir=${root_dir}/third_party/uthash
mkdir -p ${gtest_dir}
mkdir -p ${cjson_dir}
mkdir -p ${uthash_dir}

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

    if [ ${ls64} == "yes" ] ; then
        localOpt="${opt} -DLS64=1"
    fi

    cmake .. ${localOpt} -DCMAKE_BUILD_TYPE=Debug
    make_env
    make -j $(nproc)
    cd ../package
    if [ "${rpm}" == "rpm" ] ; then
        sh hlc_pack.sh debug ${1}
    fi
}

do_build_release() {
    cd ${root_dir}/build
    if [ ${ls64} == "yes" ] ; then
        localOpt="${opt} -DLS64=1"
    fi
    cmake .. ${localOpt} -DCMAKE_BUILD_TYPE=Release
    make_env
    make -j $(nproc)
    cd ../package
    if [ "${rpm}" == "rpm" ] ; then
        sh hlc_pack.sh ${1}
    fi
}

do_build_nolat() {
    # build no-lat version rpm
    cd ${root_dir}/build
    if [ ${ls64} == "yes" ] ; then
        localOpt="${opt} -DLS64=1"
    fi
    cmake .. ${localOpt} -DCMAKE_BUILD_TYPE=Release -DLATENCY_DISABLE=1
    make_env
    make -j $(nproc)
    cd ../package
    if [ "${rpm}" == "rpm" ] ; then
        sh hlc_pack.sh nolat ${1}
    fi
}

do_build_asan() {
    # build asan version rpm
    cd ${root_dir}/build
    if [ ${ls64} == "yes" ] ; then
        localOpt="${opt} -DLS64=1"
    fi
    cmake .. ${localOpt} -DCMAKE_BUILD_TYPE=Release -DUSE_ASAN=True
    make_env
    make -j $(nproc)
    cd ../package
    if [ "${rpm}" == "rpm" ] ; then
        sh hlc_pack.sh asan ${1}
    fi
}

do_build() {
    do_pmu_build
    cd build
    if [ "${type}" == "all" ] || [ "${type}" == "ALL" ] ; then
        echo "Building Debug Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set physical env flags
        ls64="yes" # enable feat-ls64
        do_build_debug physical ${rpm}

        echo "Building Debug Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="no" # disable feat-ls64
        do_build_debug sim ${rpm}

        echo "Building No-latency Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set physical env flags
        ls64="yes" # enable feat-ls64
        do_build_nolat physical ${rpm}

        echo "Building No-latency Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="no" # disable feat-ls64
        do_build_nolat sim ${rpm}

        echo "Building Release Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="yes" # enable feat-ls64
        do_build_release physical ${rpm}

        echo "Building Release Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="no" # disable feat-ls64
        do_build_release sim ${rpm}

        echo "Building Asan Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="yes" # enable feat-ls64
        do_build_asan physical ${rpm}

        echo "Building Asan Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        # set simulation env flags
        ls64="no" # disable feat-ls64
        do_build_asan sim ${rpm}

    elif [ "${type}" == "debug" ] || [ "${type}" == "DEBUG" ] ; then
        do_build_debug
    elif [ "${type}" == "nolat" ] || [ "${type}" == "NOLAT" ] ; then
        do_build_nolat
    elif [ "${type}" == "asan" ] || [ "${type}" == "ASAN" ] ; then
        do_build_asan
    else
        do_build_release
    fi
}

do_ut() {
    do_pmu_build
    cd build
    if [ "${type}" == "asan" ] || [ "${type}" == "ASAN" ] ; then
        export ASAN_OPTIONS="halt_on_error=0:detect_leaks=1:log_path=./asan_error_log:detect_odr_violation=0"
        cmake .. ${opt} -DCMAKE_BUILD_TYPE=Debug -DUT=1 -DUSE_ASAN=True
    else
        cmake .. ${opt} -DCMAKE_BUILD_TYPE=Debug -DUT=1
    fi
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

if [ "$ut" == "yes" ] ; then
    do_ut
else
    do_build
fi

