# Installation Guide

This document describes how to compile, install, and verify Hyper-Lowlatency-Communication (HLC, ultra-fast in-memory middleware for core securities trading systems) on openEuler.

## Environment Requirements

### Hardware and Networking

HLC leverages the cross-node shared memory pooling capability of UnifiedBus (UB) to replace network semantics with memory semantics. Therefore, HLC must run on a hardware platform that supports the UB architecture. Currently, HLC supports deployment of up to eight nodes (`MAX_NODE_NUM = 8`) within a single SuperPoD interconnected via an electrical network.

| Category| Requirement|
| --- | --- |
| CPU | Kunpeng 950 processor|
| Device| Kunpeng SuperPoD, supporting the UB architecture|
| Number of nodes| 1 to 8, intra-SuperPoD electrical networking|
| Memory| No strong dependency|
| Drive| No strong dependency|
| Shared memory| Depends on the UB shared memory, which is provided by ubse/ubsmd.|

### OS and Programming Language

| Category| Requirement|
| --- | --- |
| OS| openEuler 24.03 LTS SP3 (AArch64). HLC depends on the UB driver and kernel support provided by openEuler.|
| Kernel| 6.6.0-145.3.34.165.oe2403sp3 |
| Compiler| GCC 12 or later, supporting C11 (`-std=gnu17`)|
| Build tool| CMake 3.16 or later, GNU Make|
| Programming language| HLC implements `libhlc.so` in C and adapts to standard POSIX socket interfaces. The service side supports C/C++ and does not need to link to HLC.|

### Environment Dependencies

HLC relies on a series of UB components and drivers. [**Table 1** UB components and drivers](#ub-components-and-drivers) lists the version dependencies. For details, see [Installing the UB Drivers](https://support.huawei.com/enterprise/zh/doc/EDOC1100621906/5e967bc6?idPath=23710424|251364417|251364851|254884027|269670789).

**Table 1** UB components and drivers<a id="ub-components-and-drivers"></a>

| Software| Version| How to Obtain|
| --- | --- | --- |
| Kernel| 6.6.0-145.3.34.165.oe2403sp3 | Released with the latest openEuler 24.03 LTS SP3 version and installed via `yum install`.|
| UMDK| 25.12.0-B138.oe2403sp3 | Obtain it from the release of the matching version.|
| OBMM| 1.0-3.oe2403sp3 | Obtain it from the release of the matching version.|
| libummu | 1.0.4-1.oe2403sp3 | Obtain it from the release of the matching version.|
| libcdma | 1.0.4-4.oe2403sp3 | Obtain it from the release of the matching version.|
| ubutils | 1.0.2-7.oe2403sp3 | Obtain it from the release of the matching version.|
| ubctl | 1.0.3-5.oe2403sp3 | Obtain it from the release of the matching version.|
| ubs-engine | 1.0.1-1.oe2403sp3 | Obtain it from the release of the matching version (corresponding to ubse).|
| ubs-engine-client | 1.0.1-1.oe2403sp3 | Obtain it from the release of the matching version.|
| ubs-comm-lib | 1.0.0-32.oe2403sp3 | Obtain it from the release of the matching version.|
| ubs-mem-shmem | 1.0.0-14.oe2403sp3 | Obtain it from the release of the matching version (corresponding to ubsmd).|
| UBE | 2.10.0-openeuler24.03 | Obtain it from the release of the matching version.|
| UBM | 2.10.RC1-1 | Obtain it from the release of the matching version.|
| BIOS | Kunpeng Board 2.16.0.1.B001 | Obtain it from the release of the matching version.|

[**Table 2** Dependencies at build time](#dependencies-at-build-time) lists the dependencies at build time.

**Table 2** Dependencies at build time<a id="dependencies-at-build-time"></a>

| Dependency| Purpose| How to Obtain|
| --- | --- | --- |
| `securec` | Secure function library. The HLC repository uses interfaces such as `memcpy_s`.| `third_party/securec`, automatically compiled when `build.sh` is executed.|
| `cJSON` | Parses `hlc_config.json`.| `third_party/cJSON`, statically compiled into `libhlc.so`.|
| `googletest` | Unit test| `third_party/googletest`, required only for `build.sh ut`.|
| `secodefuzz` | Fuzz test framework| `third_party/secodefuzz`, required only for `build.sh fuzz`|
| `numa` | NUMA core binding check| System package `numactl-devel`|
| `readline` | Interactive command line of `hlcperf`| System package `readline-devel` (The `readline` library is required during running.)|
| `rpm-build` | Generates RPM installation packages.| System package `rpm-build`|

`build.sh` directly uses the source code in `third_party/{securec,cJSON,googletest,secodefuzz}`. Before building, ensure that these directories have been completely checked out (for example, supplemented through the dependency repository or artifact repository). Otherwise, the compilation will fail in the `make_securec` / `make_gtest` phase.

Install system dependencies:

   ```bash
   sudo yum install -y cmake make gcc gcc-c++ rpm-build \
     numactl-devel readline-devel
   ```

## Compilation and Build

### Obtaining the Source Code

```bash
git clone <HLC_repository_address> HLC-BK
cd HLC-BK
```

### Compilation Option Description

`build.sh` supports the following parameters, which can be used in combination.

| Parameter| Description| Default Value|
| --- | --- | --- |
| No parameter| Compiles the release version (simulation scenario, `LS64` disabled).| Default|
| `debug` | Compiles the debug version (`CMAKE_BUILD_TYPE=Debug`, `-g -ggdb -ftrapv` enabled).| Off|
| `nolat` | Disables latency statistics (`-DLATENCY_DISABLE`) to reduce the dotting overhead.| Off|
| `asan` | Enables AddressSanitizer / UBSan (`-DUSE_ASAN=True`).| Off|
| `physical` or `ls64`| Adds `-DLS64=1` and sets the compilation option to `-march=armv8.7-a+sve` in the physical machine scenario.| Off|
| `all` | Compiles the physical machine and simulation versions of `debug`, `nolat`, release, and `asan` in sequence.| Off|
| `pmu` | Adds `-DPMU_ENABLE=1` and compiles the PMU kernel module in `driver/` to `output/driver`.| Off|
| `rpm` | Adds `-DHLC_SKIP_RPATH=1` and calls `package/rpm/hlc_pack.sh` to generate an RPM package after the compilation is complete.| Off|
| `deb` | Calls `package/deb/hlc_pack_deb.sh` to generate a DEB package after the compilation is complete.| Off|
| `ut` | Builds and runs unit tests (GTest) to generate a coverage report.| Off|
| `fuzz` | Builds and runs fuzz tests (requiring `third_party/secodefuzz`).| Off|

Each time `build.sh` is executed, the `build/` directory is deleted and then reconfigured. Therefore, different compilation types do not affect each other.
Difference between the physical machine version and the simulation version: The physical machine version is output to `output/ub-physical/<type>`, and the simulation version is output to `output/ub-sim/<type>`.

### Compilation Procedure

1. Compile the release version. `third_party/securec` is automatically built during the first compilation.

   ```bash
   ./build.sh
   ```

2. The compilation artifacts are stored in `build/my_pkg_root`.

   ```output
   build/my_pkg_root/
   ├── lib/libhlc.so
   └── bin/hlcperf
   ```

3. Perform compilation in the physical machine scenario.

   ```bash
   ./build.sh physical
   ```

4. Disable latency statistics to obtain the release version with the lowest overhead (no statistics files such as `delay_info` are generated).

   ```bash
   ./build.sh nolat
   ```

5. Perform unit tests.

   ```bash
   ./build.sh ut
   ```

During unit tests, the `test_detail.xml` file of the repository root directory is generated and then moved to the `result/` directory by the script. The coverage page (`genhtml` product) is also output to the `result/` directory.

## Software Installation

### Generating Installation Packages

- Method 1: (Recommended) Directly package the software during compilation.

   ```bash
   ./build.sh rpm            # RPM package of the release version, output to output/ub-sim/release/
   ./build.sh physical rpm   # RPM package of the release version for physical machines, output/ub-physical/release/
   ./build.sh deb            # DEB package, output to output/ub-sim/release/
   ```

- Method 2: Package the software separately after compilation.

   ```bash
   cd package/rpm
   ./hlc_pack.sh            # Or ./hlc_pack.sh physical
   ```

The output directory contains the following files:

```output
BoostKit-HLC-1.1.RC1.aarch64.rpm
BoostKit-HLC-1.1.RC1.aarch64.debuginfo.rpm
BoostKit-HLCperf-1.1.RC1.aarch64.rpm
```

### Verifying the Integrity

To prevent software packages from being maliciously tampered with during transfer or storage, download also the verification tool and method from the [Huawei enterprise website](https://support.huawei.com/enterprise/en/tool/pgp-verify-TL1000000054) when obtaining the software packages from the [Kunpeng Download Center](https://www.hikunpeng.com/boostkit/download).

- If the verification fails, do not use the software package.
- Before an installation or upgrade, you also need to verify the signature.

### Installing HLC

Run the following commands to install HLC and the test tool:

```bash
rpm -ivh BoostKit-HLC-1.1.RC1.aarch64.rpm
rpm -ivh BoostKit-HLCperf-1.1.RC1.aarch64.rpm
```

[**Table 3** Installation directories](#installation-directories) lists the directory structure and permissions after the installation.

**Table 3** Installation directories<a id="installation-directories"></a>

| Path| Content| Permissions|
| --- | --- | --- |
| `/opt/hlc/lib/libhlc.so` | HLC main library| 550 |
| `/opt/hlc/lib/libsecurec.so` | Secure function library| 550 |
| `/opt/hlc/bin/hlc` | LD_PRELOAD startup script| 550 |
| `/opt/hlc/bin/hlcperf` | Pressure test tool (installed with `BoostKit-HLCperf`)| 550 |
| `/opt/hlc/conf` | Configuration directory| 750 |
| `/opt/hlc/conf/hlc_config.json` | Configuration file| 640 |
| `/opt/hlc/run` | Runtime statistics output directory| 770 |
| `/opt/hlc/tmp` | File lock directory| 2775 |
| `/opt/hlc/dump` | Data-plane packet dump directory| 750 |

The owner of the preceding paths is `hlc:hlc`, and the permissions on `/opt/hlc` are 770. If the `hlc` user group and user do not exist during the installation, they will be automatically created.

### Configuration File Description

Configuration file path: `/opt/hlc/conf/hlc_config.json`. You can use the environment variable `HLC_CONFIG_PATH` to select a specific configuration file. The value is a path that contains the file name. You are advised to use an absolute path. For example, specify configuration files for two service processes as follows:

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json ./app_b
```

Different processes can use different configuration files or share the same file. A single process loads only one complete configuration at a time, without merging multiple files or performing hot updates at runtime. Using different configuration files does not automatically isolate communication resources; communicating processes must still ensure compatibility across related protocols, ports, and shared resource parameters.

For details about each configuration item, see [Configuration Description](configuration_description.md).

### Configuring User Permissions

HLC depends on the ubse and ubsmd background services. Therefore, users who need to use HLC for acceleration must have the permissions of the `hlc`, `ubse`, and `ubsmd` user groups.

1. Check the current user permissions.

   ```bash
   groups <Username>
   ```

   If the command output contains `hlc`, `ubse`, and `ubsmd`, the permission requirements are met. For example:

   ```output
   hlc_test_A : hlc_test_A ubsmd ubse hlc
   ```

2. If any user group is missing, run the corresponding command to add it:

   ```bash
   sudo usermod -a -G ubsmd <Username>
   sudo usermod -a -G ubse <Username>
   sudo usermod -a -G hlc <Username>
   ```

3. Modify the `/etc/ubse/ubse_auth_default.conf` file and add the user to the `[auth.user.default]` section.

   ```text
   [auth.user.default]
   ubsmd = default_ubsm
   ubs-scheduler = default_op
   matrixplugin = default_k8s
   hlc_test_A = default_ubsm
   ```

4. Restart the ubse service for the configuration to take effect.

   ```bash
   sudo systemctl restart ubse.service
   ```

HLC controls access permissions based on the effective group ID (EGID) of Linux. Only processes with the same primary group ID can communicate with each other through HLC. If multiple independent services need to use HLC at the same time, you are advised to allocate an independent user and primary user group to each service.

### Permission Isolation Across Services

The following uses user group `hlc_test` and communication users `hlc_test_A` and `hlc_test_B` as an example to describe the typical configuration on nodes A and B.
**Processes on different nodes must have the same primary group ID to communicate over HLC**; therefore, explicitly specify the same GID when creating a user group.

1. Create user groups on nodes A and B and explicitly specify the same GID.

   ```bash
   sudo groupadd -g 2001 hlc_test
   ```

2. Create communication users belonging to the user group on nodes A and B.

   ```bash
   sudo useradd -g hlc_test -m hlc_test_A
   sudo useradd -g hlc_test -m hlc_test_B
   ```

   You can also switch existing users to this primary group.

   ```bash
   sudo usermod -g hlc_test hlc_test_A
   sudo usermod -g hlc_test hlc_test_B
   ```

3. Following the previous steps, add the supplementary groups `ubse`, `ubsmd`, and `hlc` to these users, and add authentication entries to `ubse_auth_default.conf`.

### Security Hardening Suggestions

HLC accelerates only traffic within a SuperPoD and treats the SuperPoD as a whole as a trust domain. Users are advised to implement the following security hardening measures.

1. **Avoid running HLC acceleration services as the root user**. Instead, use a dedicated common user.
2. Unify the administrator permissions on the electrical network and periodically change the login credentials.
3. Restrict ownership and permissions on `/opt/hlc`, preventing common users from writing to the `lib` and `conf` directories.
4. Data-plane dump files contain raw packets; enable the dump feature only during troubleshooting and restrict access permissions on the `dump_path` directory.
5. Configure `white_list` / `black_list` appropriately to restrict peer addresses and ports eligible for acceleration.
6. Periodically review `HLC` entries in `/var/log/messages`, focusing on abnormal disconnection and permission failure records.

## Using HLC for Acceleration

Load the HLC library via `LD_PRELOAD` at process startup to enable acceleration. Using the HLC acceleration script is recommended, as shown below:

```bash
taskset -c [CPU_core] /opt/hlc/bin/hlc [To_be_accelerated_application]
```

`taskset -c [CPU_core]` is used to optimize performance.

Ensure that HLC has at least one exclusive CPU core. If multiple processes use HLC, they must be bound to distinct isolated cores. If the application to be accelerated is CPU-intensive, one additional core needs to be allocated beyond its baseline CPU requirement.

Reason: HLCperf and its core implementation (HLC) use user-space polling for communication. As a result, a full CPU core is continuously saturated during operation (such as during send, recv, or rtt execution).

Avoid the following common anomalies:

- Avoid binding multiple accelerated processes to the same CPU core. This creates severe contention, leading to process hangs or performance degradation.
- Avoid isolating the initial CPU cores of a NUMA node. Using `numactl -C [NUMA_node]` binds a process to the node's starting CPU core (e.g., core 48). If multiple processes use this command, they all end up bound to the same core, causing the same contention described in anomaly 1.

## Common Commands

[**Table 4** Common commands](#common-commands) lists the common commands used for routine O&M and fault location.

**Table 4** Common commands<a id="common-commands"></a>

| Operation| Command|
| --- | --- |
| View the shared memory (IPC backend).| `ll /dev/shm` |
| View the shared memory (UB backend).| `ubsectl display memory -t borrow_detail` |
| Remove the shared memory (IPC backend).| `rm -rf /dev/shm/*` |
| View HLC logs.| `cat /var/log/messages \| grep HLC` |
| View ubse logs.| `cat -t /var/log/ubse/ubse.log` |
| View BeiMing ubsmd logs.| `cat -t /var/log/ubsm/ubsmd.log` |
| View the configuration file.| `vim /opt/hlc/conf/hlc_config.json` |

## tcpdump

The data dump feature can save TCP and UDP service traffic sent and received by HLC as `.pcap` files. During joint debugging or troubleshooting of sending and receiving issues, you can use `tcpdump` or Wireshark to inspect source addresses, destination addresses, ports, and packet contents. This feature is disabled by default. Before using it, verify that an HLC version supporting data dump is deployed and ensure `tcpdump` is available on the machine used to view the files.

HLC provides only the communication data dump feature and does not store or process related data. Users are responsible for ensuring data security and compliance. It is recommended to use this feature for debugging purposes only.

### Enabling Data Dump

1. Prepare the output directory. The default directory is `/opt/hlc/dump`, which is automatically created during HLC installation. If you want to write data to another directory, you need to manually create the directory and ensure that the user who runs HLC can access and write data to the directory.

   ```bash
   mkdir -p -m 0700 [Specified_directory]
   ```

2. In the JSON configuration file read during HLC startup, set `dump_enable` to 1.

   ```json
   {
       "dump": {
           "dump_enable": 1,
           "dump_path": "/opt/hlc/dump",
           "dump_flush_interval_us": 1000,
           "dump_max_file_bytes": 1073741824,
           "dump_cpu_cores": []
       }
   }
   ```

3. Restart the target HLC service process in the standard manner, run one round of send and receive operations, and then check the output directory (if `dump_path` has been modified, replace the example path with the actual path).

   ```bash
   ls -lh /opt/hlc/dump
   ```

4. Sent data is recorded in `tx_<PID>_<Sequence_number>.pcap`, and received data is recorded in `rx_<PID>_<Sequence_number>.pcap` (for example, `tx_12345_00000.pcap`). **Files are created only after data in the corresponding direction is recorded; establishing a connection alone does not create empty files.**

If no file is generated after data is sent and received, ensure that the modified configuration is the one actually loaded, the feature is enabled, and the directory is writable. Check whether HLC logs contain errors related to data dump configuration or file writing.

### Viewing and Disabling Data Dump

- The generated files can be directly opened using `tcpdump` or Wireshark.

   ```bash
   tcpdump -r /opt/hlc/dump/tx_<pid>_<seq>.pcap
   ```

- To disable the feature, change the value of `dump_enable` to 0 and restart HLC in the standard manner. After the feature is disabled, no new records will be generated, and **existing files will not be automatically deleted**.

## Uninstalling HLC

Run the following commands to uninstall HLC:

```bash
rpm -e BoostKit-HLC-1.1.RC1.aarch64.rpm
rpm -e BoostKit-HLCperf-1.1.RC1.aarch64.rpm
```

## FAQs

For details about common problems and solutions during the use of HLC, see [FAQs](./faq.md).

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|
