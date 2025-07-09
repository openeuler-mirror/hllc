#!/bin/bash
# Copyright (c) Huawei Technologies Co., Ltd. 2025. All rights reserved.
set -e
echo "clean"

execsuccess=0
execfailed=1

curd=$(pwd)
hlc_dir=$curd/..
VERSIONS=("1.0.0")  # 要生成RPM包版本
packagename=$(cat ./hlc.spec | grep '%define name' | awk -F ' ' '{print $3}')

function initialize()
{
    if [[ -d "$curd/tmp" ]]; then
        rm -rf $curd/tmp
    fi

    mkdir -p $curd/tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
    mkdir -p $curd/tmp/hlc_rpm/lib

    #so文件
    cp -rf $hlc_dir/output/lib $curd/tmp/hlc_rpm/lib

    cd $curd/tmp
    tar -zcvf hlc_rpm.tar.gz hlc_rpm/
    cp $curd/tmp/hlc_rpm.tar.gz $curd/tmp/rpmbuild/SOURCES/
    cp $curd/hlc.spec $curd/tmp/rpmbuild/SPECS/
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

        cp -R $curd/tmp/rpmbuild/RPMS/aarch64/${packagename}-${VERSION}*.aarch64.rpm $hlc_dir/output/
    done

}

function main()
{
    initialize
    pack_binary
}

main $@