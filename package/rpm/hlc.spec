# Restore old style debuginfo creation for rpm >= 4.14.
%undefine _debugsource_packages
%undefine _debuginfo_subpackages

%define name BoostKit-HLC
%define version 1.0.0
%define _topdir %(echo $PWD)/..
%define hlcbuilddir %{_builddir}/%{name}-%{version}
%define hlcinstalldir /opt
%define hlcuser hlc
%define hlcgroup hlc

Name:           %{name}
Version:        %{version}
Release:        1%{?dist}
Summary:        HLC funtion
Autoreq:        no
License:        GPL
Source0:        hlc_rpm.tar.gz

%description
HLC interface functions hlc rpm

%prep
%setup -a 0 -c -q

%build

%install
mkdir -p %buildroot%{hlcinstalldir}/hlc
mkdir -p %buildroot%{hlcinstalldir}/hlc/run
mkdir -p %buildroot%{hlcinstalldir}/hlc/tmp
cp -rf %{hlcbuilddir}/hlc_rpm/lib %buildroot%{hlcinstalldir}/hlc
cp -rf %{hlcbuilddir}/hlc_rpm/bin %buildroot%{hlcinstalldir}/hlc
cp -rf %{hlcbuilddir}/hlc_rpm/conf %buildroot%{hlcinstalldir}/hlc

%pre
if ! getent group %{hlcgroup} >/dev/null; then
    groupadd -r %{hlcgroup} 2>/dev/null || true
fi
if ! getent passwd %{hlcuser} >/dev/null; then
    useradd -r -g %{hlcgroup} -s /sbin/nologin %{hlcuser} 2>/dev/null || true
fi

%post
mkdir -p %{hlcinstalldir}/hlc/dump
chown -R hlc:hlc %{hlcinstalldir}/hlc
chmod 770 %{hlcinstalldir}/hlc
chmod 550 %{hlcinstalldir}/hlc/lib
chmod 550 %{hlcinstalldir}/hlc/bin
chmod 750 %{hlcinstalldir}/hlc/conf
chmod 770 %{hlcinstalldir}/hlc/run
chmod 2775 %{hlcinstalldir}/hlc/tmp
chmod 750 %{hlcinstalldir}/hlc/dump

chmod 550 %{hlcinstalldir}/hlc/lib/libhlc.so
chmod 550 %{hlcinstalldir}/hlc/bin/hlc
chmod 550 %{hlcinstalldir}/hlc/bin/hlctool
chmod 640 %{hlcinstalldir}/hlc/conf/hlc_config.json

%files
%defattr(-,root,root)
%{hlcinstalldir}/hlc

%changelog