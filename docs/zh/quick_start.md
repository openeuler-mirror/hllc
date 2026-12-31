# 快速入门

本文档介绍如何快速部署并验证 HLLC（Hyper-Lowlatency-Communication，面向证券核心交易系统的极速内存中间件）。

## 环境要求

### 硬件和组网要求

HLLC 基于灵衢（UB）总线的跨节点共享内存池化能力，以内存语义替代网络语义，因此必须运行在支持灵衢架构的硬件平台上。当前仅支持单机柜内通过电组网互联的超节点部署，节点数量不超过 8 个（`MAX_NODE_NUM = 8`）。

| 项目 | 要求 |
| --- | --- |
| CPU | 鲲鹏 950 处理器 |
| 整机 | 鲲鹏超节点机柜，支持灵衢架构 |
| 节点数量 | 1 ~ 8，单机柜内电组网互联 |
| 内存 | 无强依赖 |
| 硬盘 | 无强依赖 |
| 共享内存 | 依赖灵衢（UB）共享内存，由 ubse / ubsmd 提供 |

### 操作系统和编程语言

| 项目 | 要求 |
| --- | --- |
| 操作系统 | openEuler 24.03 LTS SP3（AArch64），HLLC 依赖其提供的 UB 驱动与内核支持 |
| 内核 | 6.6.0-145.3.34.165.oe2403sp3 |
| 编译器 | GCC 12 及以上 |
| 构建工具 | CMake 3.16 及以上、GNU Make |
| 编程语言 | HLLC 以 C 语言实现 `libhlc.so`，对外适配标准 POSIX socket 接口；业务侧支持 C / C++，无需链接 HLLC |

更详细的环境要求请参见《安装指南》中[环境要求](./installation_guide.md#环境要求)章节。

## 安装 HLLC

执行以下命令，安装 HLLC。以下命令以发布包为例，安装时请使用实际的 RPM 文件名。

```bash
rpm -ivh BoostKit-HLC-1.1.RC1.aarch64.rpm
rpm -ivh BoostKit-HLCperf-1.1.RC1.aarch64.rpm
```

## 用户权限

HLLC 运行时依赖 ubse 和 ubsmd 两个后台服务，因此需要使用 HLLC 进行加速的用户需要同时拥有 `hlc`、`ubse` 和 `ubsmd` 用户组的权限或者是 root 用户。

1. 通过以下命令检查指定用户是否具有对应权限。

   ```bash
   groups [用户名]
   ```

2. 如果回显同时包括 `hlc`、`ubse` 和 `ubsmd`，则表示满足权限要求，以 `hlc_test_A` 用户为例，查询命令和可能的回显如下。

   ```output
   groups hlc_test_A
   hlc_test_A : hlc_test_A ubsmd ubse hlc
   ```

如果没有相应权限，请执行以下步骤完成权限增加。将用户添加到用户组或修改 ubse 配置文件需要 sudo 权限或使用 root 用户执行。

1. 为用户添加用户组权限。

   ```bash
   sudo usermod -a -G ubsmd [用户名]
   sudo usermod -a -G ubse [用户名]
   sudo usermod -a -G hlc [用户名]
   ```

2. 修改 ubse 配置文件，为用户增加 ubse 认证权限。修改 `/etc/ubse/ubse_auth_default.conf`，在 `[auth.user.default]` 中增加如下行。

   ```bash
   [用户名] = default_ubsm
   ```

3. 以 `hlc_test_A` 为例，可能的修改如下。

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

4. 保存配置文件修改后重启 ubse 服务，使能新配置。

   ```bash
   systemctl restart ubse.service
   ```

## 配置文件说明

配置文件路径：`/opt/hlc/conf/hlc_config.json`。支持使用环境变量 `HLC_CONFIG_PATH` 选择指定的配置文件，值为包含文件名的路径，建议使用绝对路径。例如，为两个业务进程分别指定配置：

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json /opt/hlc/bin/hlc ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json /opt/hlc/bin/hlc ./app_b
```

不同进程可选择不同文件，也可共用同一文件；单个进程一次只加载一份完整配置，不做多文件合并或运行时热更新。不同配置文件不代表通信资源自动隔离，相互通信的进程仍需保持相关协议、端口及共享资源参数兼容。

各配置项详细说明请参见《[配置说明书](./configuration_description.md)》。

## 使用 HLLC 加速

在启动进程时使用 `LD_PRELOAD` 的方式加载 HLLC 库即可完成加速，建议直接使用 HLLC 提供的加速脚本，使用方式如下。

```bash
taskset -c [cpu核] /opt/hlc/bin/hlc [待加速的应用]
```

此处 `taskset -c [cpu核]` 用于优化性能。

需要保证 HLLC 有至少一个独占 CPU。若多个进程均需要使用 HLLC，需要绑定到不同的隔离核。若待加速应用本身占用 CPU 较多，需要在其 CPU 需求基础上增加一个核。

原因如下。

由于 Hlcperf 及其核心实现 HLLC 采用用户态轮询方式通信，必然会导致其运行过程中（如执行 send、recv、rtt 等）需要占满一个 CPU 核。

需要避免以下常见异常情况。

- 避免多个加速进程绑定到同一个核运行时，彼此之间存在严重竞争，导致进程卡死或运行慢。
- `numactl -C` 接受 CPU 编号列表。若按 NUMA 节点绑定 CPU，请使用 `numactl -N`。

## 运行 HLCperf

Hlcperf 是一个用于测试 HLLC 的工具，支持 Tcp 和 Udp 测试，调用方式如下。

```bash
taskset -c [cpu核] /opt/hlc/bin/hlc /opt/hlc/bin/hlcperf [一级命令]
```

常用命令及其说明如下。

|命令|描述|
|--|--|
|help|进入 tcp 或 udp 视图后查看命令说明|
|tcp|进入 tcp 视图|
|udp|进入 udp 视图|

### Tcp 测试

1. 使用一级命令 `tcp`，进入 Tcp 视图。
2. Tcp 视图结果如下。以下示例中的 fd 由各进程动态分配，请使用各自终端实际返回的值。

   - server 端示例。

      ```output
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

   - client 端示例。

      ```output
      tcp>connect 127.0.0.1:50015 127.0.0.1:50010
      Connect to server success, fd=16.
      Export addr: 0xffff80200000, name: HLC_127.0.0.1:50015_C.
      Import addr: 0xffff36000000, name: HLC_127.0.0.1:50015_S.
      tcp>rttc 16 240 0 10000 block
      Rttc success.
      tcp>close 16
      Close fd=16 success.
      ```

### Udp 测试

1. 使用一级命令 `udp`，进入 Udp 视图。
2. Udp 视图结果如下。

   - server 端示例。

      ```output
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

   - client 端示例。

      ```output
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

## 日志说明

将 `infra.stat_printf_switch` 设为 `1` 后，HLLC 在 `/opt/hlc/run` 下周期输出统计信息。时延采样需在编译时保留时延统计功能。心跳文件由链路单独创建。

- `delay_info_[pid].txt`：时延统计信息（P50/P90/P95/P99/AVG 分别表示 50/90/95/99 分位数和平均值）。
- `link_info_[pid].txt`：建链/断链信息。
- `ub_event_[pid].txt`：记录 UB_event 故障上报触发次数。
- `full_delay_info_[pid]/full_delay_info_[fd]_[pid].csv`：时延统计表。
- `heartbeat_<pid>_<fd>.txt`：记录心跳触发信息。
- pid：为该链路所在进程的进程号。
- fd：为该链路对应的 socket 文件描述符。

## 修订记录

| 文档版本 | 发布日期 | 修改说明 |
| --- | --- | --- |
| 01 | 2026-12-30 | 第一次正式发布。 |
