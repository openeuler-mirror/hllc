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
hlc_dir=$curd/../..
VERSION="1.1.RC1"
packagename=$(cat ./hlc.spec | grep '%define name' | awk -F ' ' '{print $3}')
hlcperfpackagename=$(cat ./hlcperf.spec | grep '%define name' | awk -F ' ' '{print $3}')
rpm_build_tmp="${hlc_dir}/build/rpm_build_tmp"

initialize()
{
    if [ -d "$rpm_build_tmp" ]; then
        rm -rf $rpm_build_tmp
    fi

    if [ "${sim}" = "true" ]; then
        mkdir -p $hlc_dir/output/ub-sim/${type}
        target_dir="${hlc_dir}/output/ub-sim/${type}"
    else
        mkdir -p $hlc_dir/output/ub-physical/${type}
        target_dir="${hlc_dir}/output/ub-physical/${type}"
    fi

    mkdir -p $rpm_build_tmp/rpmbuild/BUILD
    mkdir -p $rpm_build_tmp/rpmbuild/RPMS
    mkdir -p $rpm_build_tmp/rpmbuild/SOURCES
    mkdir -p $rpm_build_tmp/rpmbuild/SPECS
    mkdir -p $rpm_build_tmp/rpmbuild/SRPMS

    mkdir -p $rpm_build_tmp/hlc_rpm/lib
    mkdir -p $rpm_build_tmp/hlc_rpm/conf
    mkdir -p $rpm_build_tmp/hlc_rpm/bin

    #so文件
    cp -rf $hlc_dir/build/my_pkg_root/lib/libhlc.so $rpm_build_tmp/hlc_rpm/lib/
    cp -rf $hlc_dir/third_party/securec/lib/libsecurec.so $rpm_build_tmp/hlc_rpm/lib/

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlctool $rpm_build_tmp/hlc_rpm/bin/
    
    #conf文件
    cp -rf $hlc_dir/config.json $rpm_build_tmp/hlc_rpm/conf/hlc_config.json

    #启动脚本文件
    cp -rf $hlc_dir/conf/hlc $rpm_build_tmp/hlc_rpm/bin/

    cd $rpm_build_tmp
    tar -zcvf hlc_rpm.tar.gz hlc_rpm/
    cp $rpm_build_tmp/hlc_rpm.tar.gz $rpm_build_tmp/rpmbuild/SOURCES/
    cp $curd/hlc.spec $rpm_build_tmp/rpmbuild/SPECS/
}

initialize_hlcperf()
{
    mkdir -p $rpm_build_tmp/hlcperf_rpm/bin

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlcperf $rpm_build_tmp/hlcperf_rpm/bin

    cd $rpm_build_tmp
    tar -zcvf hlcperf_rpm.tar.gz hlcperf_rpm/
    cp $rpm_build_tmp/hlcperf_rpm.tar.gz $rpm_build_tmp/rpmbuild/SOURCES/
    cp $curd/hlcperf.spec $rpm_build_tmp/rpmbuild/SPECS/
}

pack_binary()
{
    cd $rpm_build_tmp/rpmbuild/SPECS

    if [ "${type}" = "debug" ] || [ "${type}" = "asan" ] ;then
        sed -i '1i %global __strip /bin/true' $rpm_build_tmp/rpmbuild/SPECS/hlc.spec
        sed -i '1i %global _enable_debug_package 0' $rpm_build_tmp/rpmbuild/SPECS/hlc.spec
        sed -i '1i %global debug_package %{nil}' $rpm_build_tmp/rpmbuild/SPECS/hlc.spec
    fi
    sed -e "s/%define version .*/%define version $VERSION/" $rpm_build_tmp/rpmbuild/SPECS/hlc.spec > "$rpm_build_tmp/rpmbuild/SPECS/${packagename}-${VERSION}.spec"

    rpmbuild -bb ${packagename}-${VERSION}.spec
    if [ $? -ne $execsuccess ]; then
        echo "failed"
        exit $execfailed
    fi

    cp -R $rpm_build_tmp/rpmbuild/RPMS/aarch64/${packagename}-${VERSION}*.aarch64.rpm $target_dir
    if [ "${type}" = "release" ] || [ "${type}" = "nolat" ] ;then
        cp -R $rpm_build_tmp/rpmbuild/RPMS/aarch64/${packagename}-debuginfo-${VERSION}*.aarch64.rpm $target_dir
    fi
}

pack_binary_perf()
{
    cd $rpm_build_tmp/rpmbuild/SPECS
    sed -e "s/%define version .*/%define version $VERSION/" $rpm_build_tmp/rpmbuild/SPECS/hlcperf.spec > "$rpm_build_tmp/rpmbuild/SPECS/${hlcperfpackagename}-${VERSION}.spec"
    rpmbuild -bb ${hlcperfpackagename}-${VERSION}.spec
    if [ $? -ne $execsuccess ]; then
        echo "failed"
        exit $execfailed
    fi

    cp -R $rpm_build_tmp/rpmbuild/RPMS/aarch64/${hlcperfpackagename}-${VERSION}*.aarch64.rpm $target_dir
}

main()
{
    initialize
    pack_binary
    initialize_hlcperf 
    pack_binary_perf
}

main $@