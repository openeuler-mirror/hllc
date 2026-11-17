%define name BoostKit-HLCperf
%define version 1.0.0
%define _topdir %(echo $PWD)/..
%define hlcperfbuilddir %{_builddir}/%{name}-%{version}
%define hlcperfinstalldir /opt
%define hlcuser hlc
%define hlcgroup hlc

Name:           %{name}
Version:        %{version}
Release:        1
Summary:        HLC funtion
Autoreq:        no
License:        GPL
Source0:        hlcperf_rpm.tar.gz

%description
hlcperf interface functions hlcperf rpm

%global __strip /bin/true
%global _enable_debug_package 0
%global debug_package %{nil}

%prep
%setup -a 0 -c -q

%build

%install
mkdir -p %buildroot%{hlcperfinstalldir}/hlc
cp -rf %{hlcperfbuilddir}/hlcperf_rpm/bin %buildroot%{hlcperfinstalldir}/hlc

%pre
if ! getent group %{hlcgroup} >/dev/null; then
    groupadd -r %{hlcgroup} 2>/dev/null || true
fi
if ! getent passwd %{hlcgroup} >/dev/null; then
    useradd -r -g %{hlcgroup} -s /sbin/nologin %{hlcuser} 2>/dev/null || true
fi

%post
chown -R hlc:hlc %{hlcperfinstalldir}/hlc
chmod 550 %{hlcperfinstalldir}/hlc/bin
chmod 550 %{hlcperfinstalldir}/hlc/bin/hlcperf

%files
%defattr(-,root,root)
%{hlcperfinstalldir}/hlc

%changelog