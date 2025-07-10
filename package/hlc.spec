%define name hlc
%define version 1.0.0
%define _topdir %(echo $PWD)/..
%define hlcbuilddir %{_builddir}/%{name}-%{version}
%define hlcinstalldir /opt

Name:           %{name}
Version:        %{version}
Release:        1%{?dist}
Summary:        HLC funtion
Autoreq:        no
License:        GPL
Source0:        hlc_rpm.tar.gz

%description
HLC interface functions hlc rpm

%global debug_package %{nil}

%prep
%setup -a 0 -c -q

%build

%install
mkdir -p %buildroot%{hlcinstalldir}/hlc
cp -rf %{hlcbuilddir}/hlc_rpm/lib %buildroot%{hlcinstalldir}/hlc
cp -rf %{hlcbuilddir}/hlc_rpm/conf %buildroot%{hlcinstalldir}/hlc

%post
chmod 644 %{hlcinstalldir}/hlc/lib/libhlc.so
chmod 640 %{hlcinstalldir}/hlc/conf/hlc_config.json

%files
%defattr(-,root,root)
%{hlcinstalldir}/hlc

%changelog