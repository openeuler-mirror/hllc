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
    if [ "${arg}" == "debug" ] || [ "${arg}" == "DEBUG" ] ; then
        type="debug"
    elif [ "${arg}" == "nolat" ] || [ "${arg}" == "NOLAT" ] ; then
        type="nolat"
    elif [ "${arg}" == "asan" ] || [ "${arg}" == "ASAN" ] ; then
        type="asan"
    elif [ "${arg}" == "sim" ] || [ "${arg}" == "SIM" ] ; then
        sim="true"
    elif [ "${arg}" == "physical" ] || [ "${arg}" == "PHYSICAL" ] ; then
        sim="false"
    fi
done
hlc_dir=$curd/..
target_dir=''
VERSIONS=("1.0.0")  # 要生成RPM包版本
packagename=$(cat ./hlc.spec | grep '%define name' | awk -F ' ' '{print $3}')
hlcperfpackagename=$(cat ./hlcperf.spec | grep '%define name' | awk -F ' ' '{print $3}')

function initialize()
{
    if [[ -d "$curd/tmp" ]]; then
        rm -rf $curd/tmp
    fi

    if [ "${sim}" == "true" ]; then
        mkdir -p $hlc_dir/output/ub-sim/${type}
        target_dir="${hlc_dir}/output/ub-sim/${type}"
    else
        mkdir -p $hlc_dir/output/ub-physical/${type}
        target_dir="${hlc_dir}/output/ub-physical/${type}"
    fi

    mkdir -p $curd/tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
    mkdir -p $curd/tmp/hlc_rpm/lib
    mkdir -p $curd/tmp/hlc_rpm/conf
    mkdir -p $curd/tmp/hlc_rpm/bin

    #so文件
    cp -rf $hlc_dir/build/my_pkg_root/lib/libhlc.so $curd/tmp/hlc_rpm/lib/
    cp -rf $hlc_dir/build/my_pkg_root/lib/libubsm_sdk.so $curd/tmp/hlc_rpm/lib/
    cp -rf $hlc_dir/build/my_pkg_root/lib/libmemfabric_client.so $curd/tmp/hlc_rpm/lib/

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlctool $curd/tmp/hlc_rpm/bin/
    
    #conf文件
    cp -rf $hlc_dir/conf/hlc_config.json $curd/tmp/hlc_rpm/conf/

    #启动脚本文件
    cp -rf $hlc_dir/conf/hlc $curd/tmp/hlc_rpm/bin/

    cd $curd/tmp
    tar -zcvf hlc_rpm.tar.gz hlc_rpm/
    cp $curd/tmp/hlc_rpm.tar.gz $curd/tmp/rpmbuild/SOURCES/
    cp $curd/hlc.spec $curd/tmp/rpmbuild/SPECS/
}

function initialize_hlcperf()
{
    mkdir -p $curd/tmp/hlcperf_rpm/bin

    #bin文件
    cp -rf $hlc_dir/build/my_pkg_root/bin/hlcperf $curd/tmp/hlcperf_rpm/bin

    cd $curd/tmp
    tar -zcvf hlcperf_rpm.tar.gz hlcperf_rpm/
    cp $curd/tmp/hlcperf_rpm.tar.gz $curd/tmp/rpmbuild/SOURCES/
    cp $curd/hlcperf.spec $curd/tmp/rpmbuild/SPECS/
}

function pack_binary()
{
    cd $curd/tmp/rpmbuild/SPECS
    for VERSION in "${VERSIONS[@]}"; do
        sed -e "s/%define version .*/%define version $VERSION/" $curd/tmp/rpmbuild/SPECS/hlc.spec > "$curd/tmp/rpmbuild/SPECS/${packagename}-${VERSION}.spec"
        rpmbuild -bb ${packagename}-${VERSION}.spec
        if [ $? -ne $execsuccess ]; then
            echo "failed"
            exit $execfailed
        fi

        cp -R $curd/tmp/rpmbuild/RPMS/aarch64/${packagename}-${VERSION}*.aarch64.rpm $target_dir
    done

}

function pack_binary_perf()
{
    cd $curd/tmp/rpmbuild/SPECS
    for VERSION in "${VERSIONS[@]}"; do
        sed -e "s/%define version .*/%define version $VERSION/" $curd/tmp/rpmbuild/SPECS/hlcperf.spec > "$curd/tmp/rpmbuild/SPECS/${hlcperfpackagename}-${VERSION}.spec"
        rpmbuild -bb ${hlcperfpackagename}-${VERSION}.spec
        if [ $? -ne $execsuccess ]; then
            echo "failed"
            exit $execfailed
        fi

        cp -R $curd/tmp/rpmbuild/RPMS/aarch64/${hlcperfpackagename}-${VERSION}*.aarch64.rpm $target_dir
    done

}

function main()
{
    initialize
    pack_binary
    initialize_hlcperf
    pack_binary_perf
}

main $@