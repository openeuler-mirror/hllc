#!/bin/bash
# Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
#
# HLC is licensed under Mulan PSL v2.
# You can use this software according to the terms and conditions of the Mulan PSL v2.
# You may obtain a copy of Mulan PSL v2 at:
#          http://license.coscl.org.cn/MulanPSL2
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
# EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
# MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
# See the Mulan PSL v2 for more details.
#------------------------------------------------------------------------------------
set -e

# 打包版本号，可通过 HLC_VERSION 环境变量覆盖
HLC_VERSION="${HLC_VERSION:-1.2.0}"
export HLC_VERSION

ut=no
type=release
sim=yes
rpm=norpm
deb=nodeb
for arg in "$@"
do
    if [ "${arg}" = "rpm" ] || [ "${arg}" = "RPM" ] ; then
        rpm="rpm"
    elif [ "${arg}" = "deb" ] || [ "${arg}" = "DEB" ] ; then
        deb="deb"
    elif [ "${arg}" = "ls64" ] || [ "${arg}" = "LS64" ] ; then
        sim="no"
    elif [ "${arg}" = "physical" ] || [ "${arg}" = "PHYSICAL" ] ; then
        sim="no"
    elif [ "${arg}" = "ut" ] || [ "${arg}" = "UT" ] ; then
        ut="yes"
    else
        type=${arg}
    fi
done

opt=""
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
cjson_dir=${root_dir}/third_party/cJSON/
cjson_version="1.7.19"
cjson_url="https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v${cjson_version}"
cjson_sha256="7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562"
gtest_version="1.17.0"
gtest_url="https://codeload.github.com/google/googletest/tar.gz/refs/tags/v${gtest_version}"
gtest_sha256="65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c"
libboundscheck_dir=${root_dir}/third_party/libboundscheck/
libboundscheck_url="https://gitcode.com/openeuler/libboundscheck.git"
libboundscheck_tag="v1.1.16"
libboundscheck_commit="1ae16ab92de4884eacea211dcd1989af95dae79b"

debug_secure_c_flags="-g -ggdb -fstack-protector-strong -fPIE -fPIC -ftrapv"
debug_secure_cxx_flags="-g -ggdb -fstack-protector-strong -fPIE -fPIC -ftrapv"
debug_secure_link_flags="-pie -Wl,-z,now -Wl,-z,relro -Wl,-z,noexecstack"
release_secure_c_flags="-O3 -g -fPIE -fPIC -fstack-protector-strong -D_FORTIFY_SOURCE=2"
release_secure_cxx_flags="-O3 -g -fPIE -fPIC -fstack-protector-strong -D_FORTIFY_SOURCE=2"
release_secure_link_flags="-pie -Wl,-z,now -Wl,-z,relro -Wl,-z,noexecstack -Wl,--enable-new-dtags"
strip_cmd="strip --strip-all"

download_file() {
    local url="$1"
    local output="$2"
    if command -v curl >/dev/null 2>&1; then
        curl -fL --retry 3 --retry-delay 2 --connect-timeout 15 --max-time 300 -o "${output}" "${url}"
    elif command -v wget >/dev/null 2>&1; then
        wget -T 30 -t 3 -O "${output}" "${url}"
    else
        echo "Error: curl or wget is required to download dependencies." >&2
        return 1
    fi
}

download_dependency() {
    local name="$1"
    local version="$2"
    local url="$3"
    local expected_sha256="$4"
    local dest="$5"
    local tmp_dir
    local archive
    local actual_sha256

    tmp_dir=$(mktemp -d)
    archive="${tmp_dir}/${name}-${version}.tar.gz"
    echo "Downloading ${name} ${version}..."
    if ! download_file "${url}" "${archive}"; then
        echo "Error: failed to download ${name} ${version} from ${url}." >&2
        rm -rf "${tmp_dir}"
        return 1
    fi
    actual_sha256=$(sha256sum "${archive}" | awk '{print $1}')
    if [ "${actual_sha256}" != "${expected_sha256}" ]; then
        echo "Error: SHA-256 mismatch for ${name} ${version}." >&2
        echo "  expected: ${expected_sha256}" >&2
        echo "  actual:   ${actual_sha256}" >&2
        rm -rf "${tmp_dir}"
        return 1
    fi
    rm -rf "${dest}"
    mkdir -p "${dest}"
    if ! tar -xzf "${archive}" -C "${dest}" --strip-components=1; then
        echo "Error: failed to extract ${name} ${version}." >&2
        rm -rf "${dest}" "${tmp_dir}"
        return 1
    fi
    rm -rf "${tmp_dir}"
    echo "Downloaded ${name} ${version} to ${dest}."
}

ensure_cjson() {
    if [ -f "${cjson_dir}cJSON.c" ] && [ -f "${cjson_dir}cJSON.h" ] &&
        grep -q '^#define CJSON_VERSION_MAJOR 1$' "${cjson_dir}cJSON.h" &&
        grep -q '^#define CJSON_VERSION_MINOR 7$' "${cjson_dir}cJSON.h" &&
        grep -q '^#define CJSON_VERSION_PATCH 19$' "${cjson_dir}cJSON.h"; then
        return 0
    fi
    echo "cJSON ${cjson_version} not found, downloading..."
    download_dependency "cJSON" "${cjson_version}" "${cjson_url}" "${cjson_sha256}" "${cjson_dir}"
}

ensure_googletest() {
    if [ -f "${gtest_dir}CMakeLists.txt" ] &&
        grep -q "set(GOOGLETEST_VERSION ${gtest_version})" "${gtest_dir}CMakeLists.txt"; then
        return 0
    fi
    echo "googletest ${gtest_version} not found, downloading..."
    download_dependency "googletest" "${gtest_version}" "${gtest_url}" "${gtest_sha256}" "${gtest_dir}"
}

ensure_libboundscheck() {
    local marker="${libboundscheck_dir}.hlc_commit"
    local static_lib="${libboundscheck_dir}lib/libboundscheck.a"
    if [ ! -f "${libboundscheck_dir}Makefile" ] || [ ! -f "${marker}" ] ||
        [ "$(cat "${marker}")" != "${libboundscheck_commit}" ]; then
        echo "libboundscheck ${libboundscheck_tag} (${libboundscheck_commit}) not found, downloading..."
        if ! command -v git >/dev/null 2>&1; then
            echo "Error: git is required to download libboundscheck." >&2
            return 1
        fi
        rm -rf "${libboundscheck_dir}"
        if ! GIT_TERMINAL_PROMPT=0 git clone --quiet "${libboundscheck_url}" "${libboundscheck_dir}"; then
            echo "Error: failed to clone libboundscheck from ${libboundscheck_url}." >&2
            return 1
        fi
        if ! git -C "${libboundscheck_dir}" checkout --quiet "${libboundscheck_commit}"; then
            echo "Error: failed to checkout libboundscheck commit ${libboundscheck_commit}." >&2
            return 1
        fi
        printf '%s\n' "${libboundscheck_commit}" > "${marker}"
    fi
    if [ ! -f "${static_lib}" ]; then
        echo "Building libboundscheck ${libboundscheck_tag} static library..."
        make -C "${libboundscheck_dir}" -j "$(nproc)"
        mkdir -p "${libboundscheck_dir}lib"
        ar rcs "${static_lib}" "${libboundscheck_dir}obj/"*.o
    fi
}

make_gtest() {
    if [ ! -e "${gtest_dir}/usr" ]; then
        cd ${gtest_dir}
        cmake .
        make gtest -j $(nproc)
        make install DESTDIR=${gtest_dir}
        cd -
    fi
}

make_env() {
    if [ "$1" = "ut" ] ; then
        make_gtest
    fi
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
    local lcov_ignore_errors=""
    if lcov --version 2>/dev/null | grep -qE 'LCOV version ([2-9]|[1-9][0-9]+)\.'; then
        lcov_ignore_errors="--ignore-errors inconsistent,negative,unused"
    fi
    lcov -c -d . -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "/usr/include/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "/usr/local/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "${root_dir}/test/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "*/12.3.0/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "*/14.3.0/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "*/gtest/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    lcov --remove hlc.info "*/cJSON/*" -o hlc.info --rc lcov_branch_coverage=1 ${lcov_ignore_errors}
    genhtml --branch-coverage -o result hlc.info --show-details ${lcov_ignore_errors}
    mv test_detail.xml result/
}

ensure_cjson
ensure_libboundscheck
if [ "$ut" = "yes" ] ; then
    ensure_googletest
    do_ut
else
    do_build
fi
