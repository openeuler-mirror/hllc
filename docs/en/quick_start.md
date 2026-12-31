# Quick Start

This document describes how to quickly deploy and verify Hyper-Lowlatency-Communication (HLC, ultra-fast in-memory middleware for core securities trading systems).

## Environment Requirements

- Kunpeng SuperPoD. A maximum of eight nodes can be interconnected through electrical networking in a single SuperPoD.
- openEuler 24.03 LTS SP3 (AArch64). The ubse and ubsmd services have been installed and are running properly.
- You have obtained the `BoostKit-HLC` and `BoostKit-HLCperf` installation packages.
- The user who runs HLC has the permissions of the `hlc`, `ubse`, and `ubsmd` user groups.

For details about the environment requirements, see [Environment Requirements](./installation_guide.md#environment-requirements) in the *Installation Guide*.

## HLC Installation

Run the following commands to install HLC:

```bash
rpm -ivh BoostKit-HLC-1.1.RC1.aarch64.rpm
rpm -ivh BoostKit-HLCperf-1.1.RC1.aarch64.rpm
```

## User Permissions

HLC depends on the ubse and ubsmd background services. Therefore, users who want to use HLC for acceleration must have the permissions of the `hlc`, `ubse`, and `ubsmd` user groups or the `root` user.

1. Run the following command to check whether the specified user has the corresponding permissions:

   ```bash
   groups [Username]
   ```

2. If the command output contains `hlc`, `ubse`, and `ubsmd`, the permission requirements are met. The following uses the `hlc_test_A` user as an example. The query command and possible command output are as follows:

   ```output
   groups hlc_test_A
   hlc_test : hlc_test ubsmd ubse hlc
   ```

If the user does not have the permissions, perform the following steps to add the permissions. To add a user to a user group or modify the ubse configuration file, you must have the `sudo` permission or log in as the `root` user.

1. Add user group permissions for the user.

   ```bash
   sudo usermod -a -G ubsmd [Username]
   sudo usermod -a -G ubse [Username]
   sudo usermod -a -G hlc [Username]
   ```

2. Modify the ubse configuration file to add the ubse authentication permission for the user. Modify the `/etc/ubse/ubse_auth_default.conf` file and add the following line to `[auth.user.default]`:

   ```bash
   [Username] = default_ubsm
   ```

3. The following uses `hlc_test` as an example to show the possible modification:

   ```bash
   # Default authentication configuration file
   # Defines base user-role and role-permission mappings with priority flags.
   [auth.user.default]
   # Section for default user-to-role mappings.
   ubsmd = default_ubsm
   ubs-scheduler = default_op
   matrixplugin = default_k8s
   hlc_test_A = default_ubsm
   [auth.role.default]
   ...
   ```

4. Save the configuration file and restart the ubse service to enable the new configuration.

   ```bash
   systemctl restart ubse.service
   ```

## Configuration File Description

Configuration file path: `/opt/hlc/conf/hlc_config.json`. You can use the environment variable `HLC_CONFIG_PATH` to select a specific configuration file. The value is a path that contains the file name. You are advised to use an absolute path. For example, specify configuration files for two service processes as follows:

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json ./app_b
```

Different processes can use different configuration files or share the same file. A single process loads only one complete configuration at a time, without merging multiple files or performing hot updates at runtime. Using different configuration files does not automatically isolate communication resources; communicating processes must still ensure compatibility across related protocols, ports, and shared resource parameters.

For details about each configuration item, see [Configuration Description](configuration_description.md).

## Using HLC for Acceleration

Load the HLC library via `LD_PRELOAD` at process startup to enable acceleration. Using the HLC acceleration script is recommended, as shown below:

```bash
taskset -c [CPU_core] /opt/hlc/bin/hlc [To_be_accelerated_application]
```

`taskset -c [CPU_core]` is used to optimize performance.

Ensure that HLC has at least one exclusive CPU core. If multiple processes use HLC, they must be bound to distinct isolated cores. If the application to be accelerated is CPU-intensive, one additional core needs to be allocated beyond its baseline CPU requirement.

Here is the reason:

HLCperf and its core implementation (HLC) use user-space polling for communication. As a result, a full CPU core is continuously saturated during operation (such as during send, recv, or rtt execution).

Avoid the following common anomalies:

- Avoid binding multiple accelerated processes to the same CPU core. This creates severe contention, leading to process hangs or performance degradation.
- Avoid isolating the initial CPU cores of a NUMA node. Using `numactl -C [NUMA_node]` binds a process to the node's starting CPU core (e.g., core 48). If multiple processes use this command, they all end up bound to the same core, causing the same contention described in anomaly 1.

## Running HLCperf

HLCperf is used to test HLC. It supports TCP and UDP tests. The invoking method is as follows:

```bash
taskset -c [CPU_core] /opt/hlc/bin/hlcperf [First-level command]
```

The following table lists the common commands and their descriptions.

|Command|Description|
|--|--|
|help|Display the help information.|
|tcp|Enter the TCP view.|
|udp|Enter the UDP view.|

### TCP Test

1. Run the first-level command `tcp` to enter the TCP view.
2. The TCP view results are as follows.

   - Example on the server:

      ```text
      tcp>listen 127.0.0.1:50010
      Listen fd: 7.
      addr: 0xffffa8200000, name: HLC_127.0.0.1:50010_LISTENER
      tcp>accept 7
      Accept serverFd=7 success, acceptFd=8, client addr="127.0.0.1" port=50015.
      tcp>rtts 8 240 0 10000 block
      Rtts success.
      tcp>close 7
      Close fd=7 success.
      tcp>close 8
      Close fd=8 success.
      ```
 
   - Example on the client:

      ```text
      tcp>connect 127.0.0.1:50015 127.0.0.1:50010
      Connect to server success, fd=16.
      Export addr: 0xffff80200000, name: HLC_127.0.0.1:50015_C.
      Import addr: 0xffff36000000, name: HLC_127.0.0.1:50015_S.
      tcp>rttc 7 240 0 10000 block
      Rttc success.
      tcp>close 7
      Close fd=7 success.
      ```

### UDP Test

1. Run the first-level command `udp` to enter the UDP view.
2. The UDP view results are as follows.

   - Example on the server:

      ```text
      HlcInit success.
      Current PID=2691487
      Current process run in core=97
      18 threads are reassigned to the hlc timer cores.
      Socket created successfully fd:16.
      udp>bind 127.0.0.1:50001
      Listener addr: 0xffff6ca00000, shmname: HLC_7F000001:C351_LISTENER.
      Bind addr success.
      udp>rtts 256 1 20
      Rtts success.
      udp>close
      Socket close success.
      udp>exit
      ```

   - Example on the client:

      ```text
      HlcInit success.
      Current PID=2988498
      Current process run in core=100
      18 threads are reassigned to the hlc timer cores.
      Socket created successfully fd:16.
      udp>bind 127.0.0.1:50000
      Listener addr: 0xffff3d000000, shmname: HLC_7F000001:C350_LISTENER.
      Bind addr success.
      udp>rttc 127.0.0.1:50001 256 1 20
      Rttc success.
      udp>close
      Socket close success.
      udp>exit
      ```

## Log Description

HLCperf generates the following files in the `/opt/hlc/run` directory:

- `delay_info_[pid].txt`: delay statistics (P50, P90, P95, P99, and AVG represent the 50th, 90th, 95th, and 99th percentiles and average value, respectively)
- `link_info_[pid].txt`: link setup/disconnection information
- `ub_event_[pid].txt`: reported UB_event fault count
- `full_delay_info_[pid]/full_delay_info_[num]_[pid].csv`: delay statistics table
- `heartbeat_<pid>_<fd>.txt`: heartbeat triggering information
- `pid`: ID of the process associated with the link
- `fd`: socket file descriptor of the link

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|
