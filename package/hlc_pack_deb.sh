#!/bin/bash
# Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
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
HLC_PKG_VERSION="1.0.0"
HLC_PKG_RELEASE="1"
HLC_PKG_ARCH="arm64"
HLC_PKG_MAINTAINER="HLC Software"
HLC_PKG_DESCRIPTION_SHORT="HLC interface functions hlc deb"
HLC_PKG_DESCRIPTION_LONG="HLC interface functions hlc deb, include .so file and configure file"

# 设置hlcperf默认值
HLCPERF_PKG_NAME="hlcperf"
HLCPERF_PKG_VERSION="1.0.0"
HLCPERF_PKG_RELEASE="1"
HLCPERF_PKG_ARCH="arm64"
HLCPERF_PKG_MAINTAINER="hlcperf Software"
HLCPERF_PKG_DESCRIPTION_SHORT="hlcperf interface functions hlcperf deb"
HLCPERF_PKG_DESCRIPTION_LONG="hlcperf interface functions hlcperf deb, include hlcperf file"

hlc_dir=$(pwd)/..
target_dir=''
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
    mkdir -p "$HLC_DEBIAN_DIR"

    #so文件
    cp -rf $hlc_dir/build/my_pkg_root/lib/libhlc.so ${HLC_WORK_DIR}${INSTALL_DIR}/lib
    cp -rf $hlc_dir/third_party/securec/lib/libsecurec.so ${HLC_WORK_DIR}${INSTALL_DIR}/lib

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlctool ${HLC_WORK_DIR}${INSTALL_DIR}/bin
    
    #conf文件
    cp -rf $hlc_dir/conf/hlc_config.json ${HLC_WORK_DIR}${INSTALL_DIR}/conf

    #启动脚本文件
    cp -rf $hlc_dir/conf/hlc ${HLC_WORK_DIR}${INSTALL_DIR}/bin
}

create_hlc_control_file()
{
echo "Create control file..."
cat > "$HLC_DEBIAN_DIR/control" << EOF
Package: $HLC_PKG_NAME
Version: $HLC_PKG_VERSION-$HLC_PKG_RELEASE
Architecture: $HLC_PKG_ARCH
Maintainer: $HLC_PKG_MAINTAINER
Description: $HLC_PKG_DESCRIPTION_SHORT$HLC_PKG_DESCRIPTION_LONG
EOF
}

create_hlc_postinst_file()
{

echo "create postinst file..."
cat > "$HLC_DEBIAN_DIR/postinst" << 'EOF'
#!/bin/bash
set -e

INSTALL_DIR=/opt/hlc
echo "========================================"

chmod 750 $INSTALL_DIR
chmod 550 $INSTALL_DIR/lib
chmod 550 $INSTALL_DIR/bin
chmod 750 $INSTALL_DIR/conf

chmod 550 $INSTALL_DIR/lib/libhlc.so
chmod 550 $INSTALL_DIR/bin/hlc
chmod 550 $INSTALL_DIR/bin/hlctool
chmod 640 $INSTALL_DIR/conf/hlc_config.json

echo "install success..."
echo "========================================"
echo "install path: $INSTALL_DIR"
EOF
chmod 755 "$HLC_DEBIAN_DIR/postinst"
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
echo "Create control file..."
cat > "$HLCPERF_DEBIAN_DIR/control" << EOF
Package: $HLCPERF_PKG_NAME
Version: $HLCPERF_PKG_VERSION-$HLCPERF_PKG_RELEASE
Architecture: $HLCPERF_PKG_ARCH
Maintainer: $HLCPERF_PKG_MAINTAINER
Description: $HLCPERF_PKG_DESCRIPTION_LONG
EOF
}

create_hlcperf_postinst_file()
{
echo "create postinst file..."
cat > "$HLCPERF_DEBIAN_DIR/postinst" << 'EOF'
#!/bin/bash
set -e

INSTALL_DIR=/opt/hlc
echo "========================================"

chmod 750 $INSTALL_DIR
chmod 550 $INSTALL_DIR/bin
chmod 550 $INSTALL_DIR/bin/hlcperf

echo "install success..."
echo "========================================"
echo "install path: $INSTALL_DIR"
EOF
chmod 755 "$HLCPERF_DEBIAN_DIR/postinst"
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
}

main()
{
    initialize_deb
    pack_deb_binary
    initialize_perf_deb
    pack_deb_perf_binary
}
main $@
