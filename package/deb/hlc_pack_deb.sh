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
set -e
echo "clean"
execsuccess=0
execfailed=1
curd=$(pwd)
echo "curd : ${curd}"
sim=true;
type=release
for arg in "$@"
do
    if [ "${arg}" = "debug" ] || [ "${arg}" = "DEBUG" ] ; then
        type="debug"
    elif [ "${arg}" = "nolat" ] || [ "${arg}" = "NOLAT" ] ; then
        type="nolat"
    elif [ "${arg}" = "asan" ] || [ "${arg}" = "ASAN" ] ; then
        type="asan"
    elif [ "${arg}" = "sim" ] || [ "${arg}" = "SIM" ] ; then
        sim="true"
    elif [ "${arg}" = "physical" ] || [ "${arg}" = "PHYSICAL" ] ; then
        sim="false"
    fi
done

# 设置hlc默认值
HLC_PKG_NAME="hlc"
HLC_PKG_VERSION="${HLC_VERSION:-1.2.0}"
HLC_PKG_RELEASE="1"
HLC_PKG_ARCH="arm64"

# 设置hlcperf默认值
HLCPERF_PKG_NAME="hlcperf"
HLCPERF_PKG_VERSION="${HLC_VERSION:-1.2.0}"
HLCPERF_PKG_RELEASE="1"
HLCPERF_PKG_ARCH="arm64"

hlc_dir=$(pwd)/../..
# 设置默认输出目录和安装目录
INSTALL_DIR=/opt/hlc
TMP_DIR="${hlc_dir}/build/deb_build_tmp"
# hlc完整的包名
HLC_FULL_PKG_NAME="${HLC_PKG_NAME}_${HLC_PKG_VERSION}-${HLC_PKG_RELEASE}_${HLC_PKG_ARCH}"
HLC_WORK_DIR="${TMP_DIR}/${HLC_FULL_PKG_NAME}"
HLC_DEBIAN_DIR="${TMP_DIR}/${HLC_FULL_PKG_NAME}/DEBIAN"
# hlcperf完整的包名
HLCPERF_FULL_PKG_NAME="${HLCPERF_PKG_NAME}_${HLCPERF_PKG_VERSION}-${HLCPERF_PKG_RELEASE}_${HLCPERF_PKG_ARCH}"
HLCPERF_WORK_DIR="${TMP_DIR}/${HLCPERF_FULL_PKG_NAME}"
HLCPERF_DEBIAN_DIR="${TMP_DIR}/${HLCPERF_FULL_PKG_NAME}/DEBIAN"

initialize_deb()
{
    if [ "${sim}" = "true" ]; then
        mkdir -p $hlc_dir/output/ub-sim/${type}
        target_dir="${hlc_dir}/output/ub-sim/${type}"
    else
        mkdir -p $hlc_dir/output/ub-physical/${type}
        target_dir="${hlc_dir}/output/ub-physical/${type}"
    fi 
    if [ -d "${TMP_DIR}" ]; then
        rm -rf "${TMP_DIR}"
    fi
    # 创建目录结构
    echo "Create file dir..."
    mkdir -p "$HLC_WORK_DIR${INSTALL_DIR}"
    mkdir -p "${HLC_WORK_DIR}${INSTALL_DIR}/lib"
    mkdir -p "${HLC_WORK_DIR}${INSTALL_DIR}/conf"
    mkdir -p "${HLC_WORK_DIR}${INSTALL_DIR}/bin"
    mkdir -p "${HLC_WORK_DIR}${INSTALL_DIR}/run"
    mkdir -p "${HLC_WORK_DIR}${INSTALL_DIR}/tmp"
    mkdir -p "$HLC_DEBIAN_DIR"

    #so文件
    cp -rf $hlc_dir/build/my_pkg_root/lib/libhlc.so ${HLC_WORK_DIR}${INSTALL_DIR}/lib

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlctool ${HLC_WORK_DIR}${INSTALL_DIR}/bin
    
    #conf文件
    cp -rf $hlc_dir/config.json ${HLC_WORK_DIR}${INSTALL_DIR}/conf/hlc_config.json

    #启动脚本文件
    cp -rf $hlc_dir/conf/hlc ${HLC_WORK_DIR}${INSTALL_DIR}/bin
}

create_hlc_control_file()
{
    cp -rfp hlc_control "$HLC_DEBIAN_DIR/control"
    sed -i "s/^Version: .*/Version: ${HLC_PKG_VERSION}-${HLC_PKG_RELEASE}/" "$HLC_DEBIAN_DIR/control"
}

create_hlc_postinst_file()
{
    cp -rfp hlc_postinst "$HLC_DEBIAN_DIR/postinst"
}

pack_deb_binary()
{
    # 创建control文件
    create_hlc_control_file

    # 创建postinst脚本（安装后执行）
    create_hlc_postinst_file

    # 打包成.deb文件
    echo "start pack..."
    cd "$TMP_DIR"
    dpkg-deb --build --root-owner-group "$(basename "$HLC_WORK_DIR")"

    if [ $? -ne $execsuccess ]; then
        echo "failed"
        exit $execfailed
    fi
    cp -R "${TMP_DIR}/${HLC_FULL_PKG_NAME}.deb" $target_dir

    echo "success"
    echo "hlc package info..."
    dpkg-deb --info $target_dir/${HLC_FULL_PKG_NAME}.deb
    dpkg-deb --contents $target_dir/${HLC_FULL_PKG_NAME}.deb | head -20
    cd -
}

initialize_perf_deb()
{
    # 创建目录结构
    echo "Create file dir..."
    mkdir -p "${HLCPERF_WORK_DIR}${INSTALL_DIR}"
    mkdir -p "${HLCPERF_WORK_DIR}${INSTALL_DIR}/bin"
    mkdir -p "${HLCPERF_DEBIAN_DIR}"

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlcperf ${HLCPERF_WORK_DIR}${INSTALL_DIR}/bin
}

create_hlcperf_control_file()
{
    cp -rfp hlcperf_control "$HLCPERF_DEBIAN_DIR/control"
    sed -i "s/^Version: .*/Version: ${HLCPERF_PKG_VERSION}-${HLCPERF_PKG_RELEASE}/" "$HLCPERF_DEBIAN_DIR/control"
}

create_hlcperf_postinst_file()
{
    cp -rfp hlcperf_postinst "$HLCPERF_DEBIAN_DIR/postinst"
}

pack_deb_perf_binary()
{
    # 创建control文件
    create_hlcperf_control_file

    # 创建postinst脚本（安装后执行）
    create_hlcperf_postinst_file

    # 打包成.deb文件
    echo "start pack..."
    cd "$TMP_DIR"
    dpkg-deb --build --root-owner-group "$(basename "$HLCPERF_WORK_DIR")"
    echo $PWD
    echo $hlc_dir

    if [ $? -ne $execsuccess ]; then
        echo "failed"
        exit $execfailed
    fi
    cp -R ${TMP_DIR}/${HLCPERF_FULL_PKG_NAME}.deb $target_dir

    echo "success"
    echo "hlcperf package info..."
    dpkg-deb --info $target_dir/${HLCPERF_FULL_PKG_NAME}.deb
    dpkg-deb --contents $target_dir/${HLCPERF_FULL_PKG_NAME}.deb | head -20
    cd -
}

main()
{
    initialize_deb
    pack_deb_binary
    initialize_perf_deb
    pack_deb_perf_binary
}
main $@
