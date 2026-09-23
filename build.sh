#!/bin/bash
#------------------------------------------------------------------------------------
# Copyright: Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
#-----------------------------------------------------------------------------------
set -e

ut=no
type=release
pmu=disable
sim=yes
rpm=norpm
deb=nodeb
rack_type=old
fuzz=no
for arg in "$@"
do
    if [ "${arg}" = "pmu" ] || [ "${arg}" = "PMU" ] ; then
        pmu="enable"
    elif [ "${arg}" = "rpm" ] || [ "${arg}" = "RPM" ] ; then
        rpm="rpm"
    elif [ "${arg}" = "deb" ] || [ "${arg}" = "DEB" ] ; then
        deb="deb"
    elif [ "${arg}" = "newrack" ] || [ "${arg}" = "NEWRACK" ] ; then
        rack_type="new"
    elif [ "${arg}" = "ls64" ] || [ "${arg}" = "LS64" ] ; then
        sim="no"
    elif [ "${arg}" = "physical" ] || [ "${arg}" = "PHYSICAL" ] ; then
        sim="no"
    elif [ "${arg}" = "ut" ] || [ "${arg}" = "UT" ] ; then
        ut="yes"
    elif [ "${arg}" = "fuzz" ] || [ "${arg}" = "FUZZ" ] ; then
        fuzz="yes"
    else
        type=${arg}
    fi
done

opt=""
if [ "${pmu}" = "enable" ] ; then
    opt="${opt} -DPMU_ENABLE=1"
fi
if [ "${rack_type}" = "new" ] ; then
    opt="${opt} -DNEW_RACK_SHM=1"
fi

if [ "${rpm}" = "rpm" ]; then
    opt="${opt} -DHLC_SKIP_RPATH=1"
fi

rm -rf build
rm -rf hlc/hlc_test.log
mkdir -p build
mkdir -p output

cd "$(dirname "$0")"
root_dir=$(pwd)
echo "root dir: ${root_dir}"
gtest_dir=${root_dir}/third_party/googletest/
securec_dir=${root_dir}/third_party/securec/
cjson_dir=${root_dir}/third_party/cJSON/
fuzz_dir=${root_dir}/third_party/secodefuzz/

debug_secure_c_flags="-g -ggdb -fstack-protector-strong -fPIE -fPIC -ftrapv"
debug_secure_cxx_flags="-g -ggdb -fstack-protector-strong -fPIE -fPIC -ftrapv"
debug_secure_link_flags="-pie -Wl,-z,now -Wl,-z,relro -Wl,-z,noexecstack"
release_secure_c_flags="-O3 -g -fPIE -fPIC -fstack-protector-strong -D_FORTIFY_SOURCE=2"
release_secure_cxx_flags="-O3 -g -fPIE -fPIC -fstack-protector-strong -D_FORTIFY_SOURCE=2"
release_secure_link_flags="-pie -Wl,-z,now -Wl,-z,relro -Wl,-z,noexecstack -Wl,--disable-new-dtags"
strip_cmd="strip --strip-all"

make_gtest() {
    if [ ! -e "${gtest_dir}/usr" ]; then
        cd ${gtest_dir}
        cmake .
        make gtest -j $(nproc)
        make install DESTDIR=${gtest_dir}
        cd -
    fi
}

make_securec() {
    if [ ! -e "${securec_dir}/lib" ]; then
        cd ${securec_dir}/src
        make
        cd -
    fi
}

make_fuzz() {
    if [ ! -e "${fuzz_dir}/build" ]; then
        mkdir -p "${fuzz_dir}/build"
        cd "${fuzz_dir}/build"
        cmake ..
        make -j $(nproc)
        cd -
    fi
}

make_env() {
    make_securec
    if [ "$1" = "ut" ] ; then
        make_gtest
    elif [ "$1" = "fuzz" ] ; then
        make_gtest
        make_fuzz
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
    local pack_dir_name="sim"
    local local_opt="${opt}"
    if [ "$1" = "no" ] ; then
        local_opt="${opt} -DLS64=1"
        pack_dir_name="physical"
    fi

    cmake .. ${local_opt} -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_C_FLAGS="${debug_secure_c_flags}"  \
        -DCMAKE_CXX_FLAGS="${debug_secure_cxx_flags}"  \
        -DCMAKE_EXE_LINKER_FLAGS="${debug_secure_link_flags}" \
        -DCMAKE_SHARED_LINKER_FLAGS="${debug_secure_link_flags}" \
        -DCMAKE_MODULE_LINKER_FLAGS="${debug_secure_link_flags}" || exit 1

    make_env
    make -j $(nproc)
    if [ "${rpm}" = "rpm" ] ; then
        cd ../package/rpm
        sh hlc_pack.sh debug ${pack_dir_name}
        cd -
    fi
    if [ "${deb}" = "deb" ] ; then
        cd ../package/deb
        sh hlc_pack_deb.sh debug ${pack_dir_name}
        cd -
    fi
}

do_build_release() {
    cd ${root_dir}/build
    local pack_dir_name="sim"
    local local_opt="${opt}"
    if [ "$1" = "no" ] ; then
        local_opt="${opt} -DLS64=1"
        pack_dir_name="physical"
    fi

    # Skip RPATH to prevent runtime path injection
    cmake .. ${local_opt} -DCMAKE_C_FLAGS="${release_secure_c_flags}" \
      -DCMAKE_CXX_FLAGS="${release_secure_cxx_flags}" \
      -DCMAKE_EXE_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_SHARED_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_MODULE_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_SKIP_RPATH=ON \
      -DCMAKE_STRIP="/usr/bin/strip" || exit 1

    make_env
    make -j $(nproc)
    # Do not strip here; keep -g debug info for rpmbuild to extract into the debuginfo subpackage
    if [ "${rpm}" = "rpm" ] ; then
        cd ../package/rpm
        sh hlc_pack.sh ${pack_dir_name}
        cd -
    fi
    if [ "${deb}" = "deb" ] ; then
        find ./my_pkg_root/lib/ -maxdepth 1 -type f -name "*.so*" -exec ${strip_cmd} {} \;
        ${strip_cmd} ./my_pkg_root/bin/*
        ${strip_cmd} ../third_party/securec/lib/libsecurec.so
        cd ../package/deb
        sh hlc_pack_deb.sh ${pack_dir_name}
        cd -
    fi
}

do_build_nolat() {
    # build no-lat version rpm
    cd ${root_dir}/build
    local pack_dir_name="sim"
    local local_opt="${opt}"
    if [ "$1" = "no" ] ; then
        local_opt="${opt} -DLS64=1"
        pack_dir_name="physical"
    fi

    # Skip RPATH to prevent runtime path injection
    cmake .. ${local_opt} -DCMAKE_C_FLAGS="${release_secure_c_flags}" \
      -DCMAKE_CXX_FLAGS="${release_secure_cxx_flags}" \
      -DCMAKE_EXE_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_SHARED_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_MODULE_LINKER_FLAGS="${release_secure_link_flags}" \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_SKIP_RPATH=ON \
      -DCMAKE_STRIP="/usr/bin/strip" \
      -DLATENCY_DISABLE=1 || exit 1

    make_env
    make -j $(nproc)
    # Do not strip here; keep -g debug info for rpmbuild to extract into the debuginfo subpackage
    if [ "${rpm}" = "rpm" ] ; then
        cd ../package/rpm
        sh hlc_pack.sh nolat ${pack_dir_name}
        cd -
    fi
    if [ "${deb}" = "deb" ] ; then
        find ./my_pkg_root/lib/ -maxdepth 1 -type f -name "*.so*" -exec ${strip_cmd} {} \;
        ${strip_cmd} ./my_pkg_root/bin/*
        ${strip_cmd} ../third_party/securec/lib/libsecurec.so
        cd ../package/deb
        sh hlc_pack_deb.sh nolat ${pack_dir_name}
        cd -
    fi
}

do_build_asan() {
    # build asan version rpm
    cd ${root_dir}/build
    local pack_dir_name="sim"
    local local_opt="${opt}"
    if [ "$1" = "no" ] ; then
        local_opt="${opt} -DLS64=1"
        pack_dir_name="physical"
    fi

    cmake .. ${local_opt} -DCMAKE_C_FLAGS="${debug_secure_c_flags}" \
      -DCMAKE_CXX_FLAGS="${debug_secure_cxx_flags}" \
      -DCMAKE_EXE_LINKER_FLAGS="${debug_secure_link_flags}" \
      -DCMAKE_SHARED_LINKER_FLAGS="${debug_secure_link_flags}" \
      -DCMAKE_MODULE_LINKER_FLAGS="${debug_secure_link_flags}" \
      -DCMAKE_BUILD_TYPE=Debug \
      -DUSE_ASAN=True || exit 1

    make_env
    make -j $(nproc)
    if [ "${rpm}" = "rpm" ] ; then
        cd ../package/rpm
        sh hlc_pack.sh asan ${pack_dir_name}
        cd -
    fi
    if [ "${deb}" = "deb" ] ; then
        cd ../package/deb
        sh hlc_pack_deb.sh asan ${pack_dir_name}
        cd -
    fi
}

do_build() {
    do_pmu_build
    cd build
    if [ "${type}" = "all" ] || [ "${type}" = "ALL" ] ; then
        echo "Building Debug Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_debug "no" ${rpm} ${deb}

        echo "Building Debug Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_debug "yes" ${rpm} ${deb}

        echo "Building No-latency Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_nolat "no" ${rpm} ${deb}

        echo "Building No-latency Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_nolat "yes" ${rpm} ${deb}

        echo "Building Release Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_release "no" ${rpm} ${deb}

        echo "Building Release Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_release "yes" ${rpm} ${deb}

        echo "Building Asan Physical Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_asan "no" ${rpm} ${deb}

        echo "Building Asan Simulation Version"
        cd ${root_dir}
        rm -rf build
        mkdir -p build
        cd build
        do_build_asan "yes" ${rpm} ${deb}

    elif [ "${type}" = "debug" ] || [ "${type}" = "DEBUG" ] ; then
        do_build_debug ${sim}
    elif [ "${type}" = "nolat" ] || [ "${type}" = "NOLAT" ] ; then
        do_build_nolat ${sim}
    elif [ "${type}" = "asan" ] || [ "${type}" = "ASAN" ] ; then
        do_build_asan ${sim}
    else
        do_build_release ${sim}
    fi
}

do_ut() {
    do_pmu_build
    cd build
    if [ "${type}" = "asan" ] || [ "${type}" = "ASAN" ] ; then
        export ASAN_OPTIONS="halt_on_error=0:detect_leaks=1:log_path=./asan_error_log:detect_odr_violation=0"
        cmake .. ${opt} -DCMAKE_BUILD_TYPE=Debug -DUT=1 -DUSE_ASAN=True
    else
        cmake .. ${opt} -DCMAKE_BUILD_TYPE=Debug -DUT=1
    fi
    make_env "ut"
    make -j $(nproc)

    cd ${root_dir}
    rm -f /dev/shm/HLC_*
    ./build/my_pkg_root/bin/hlc_test --gtest_output=xml:test_detail.xml
    lcov -c -d . -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/include/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "/usr/local/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "${root_dir}/test/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/12.3.0/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/14.3.0/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/gtest/*" -o hlc.info --rc lcov_branch_coverage=1
    lcov --remove hlc.info "*/cJSON/*" -o hlc.info --rc lcov_branch_coverage=1
    genhtml --branch-coverage -o result hlc.info --show-details
    mv test_detail.xml result/
}

do_fuzz() {
    do_pmu_build
    cd build
    cmake .. ${opt} -DCMAKE_BUILD_TYPE=Debug -DUT=1 -DUSE_FUZZ=True
    make_env "fuzz"
    make -j $(nproc)

    cd ${root_dir}
    ASAN_OPTIONS=detect_odr_violation=0 ./build/my_pkg_root/bin/hlc_test --gtest_filter="*_DTFUZZ"
}

if [ "$ut" = "yes" ] ; then
    do_ut
elif [ "$fuzz" = "yes" ] ; then
    do_fuzz
else
    do_build
fi

