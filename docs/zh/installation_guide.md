Copyright (c) 2026 Huawei Technologies Co., Ltd.

This work (HLC 安装指南) is licensed under the Creative Commons Attribution 4.0 International License (CC BY 4.0).
To view a copy of this license, visit https://creativecommons.org/licenses/by/4.0

# 安装指南

本文介绍如何在 openEuler 环境编译、安装并验证证券低时延 HLC。

## 环境要求

### 硬件和组网要求

HLC 基于灵衢（UB）总线的跨节点共享内存池化能力，以内存语义替代网络语义，因此必须运行在支持灵衢架构的硬件平台上。当前仅支持单机柜内通过电组网互联的超节点部署，节点数量不超过 8 个（`MAX_NODE_NUM = 8`）。

| 类别 | 要求 |
| --- | --- |
| CPU | 鲲鹏 950 处理器 |
| 整机 | 鲲鹏超节点机柜，支持灵衢架构 |
| 节点数量 | 1 ~ 8，单机柜内电组网互联 |
| 内存 | 无强依赖 |
| 硬盘 | 无强依赖 |
| 共享内存 | 依赖灵衢（UB）共享内存，由 ubse / ubsmd 提供 |

### 操作系统和编程语言

| 类别 | 要求 |
| --- | --- |
| 操作系统 | openEuler 24.03 LTS SP3（AArch64），HLC 依赖其提供的 UB 驱动与内核支持 |
| 内核 | 6.6.0-145.3.34.165.oe2403sp3 |
| 编译器 | GCC 12 及以上 |
| 构建工具 | CMake 3.16 及以上、GNU Make |
| 编程语言 | HLC 以 C 语言实现 `libhlc.so`，对外适配标准 POSIX socket 接口；业务侧支持 C / C++，无需链接 HLC |

### 安装环境依赖

HLC 运行依赖一系列 UB 相关组件与驱动，版本要求如[**表 1** UB相关组件和驱动](#UB相关组件和驱动)所示。详细安装指导请参见《安装UB使能驱动》。

**表 1** UB相关组件和驱动<a id="UB相关组件和驱动"></a>

| 软件名 | 版本 | 获取路径 |
| --- | --- | --- |
| kernel | 6.6.0-145.3.34.165.oe2403sp3 | 跟随 openEuler 24.03 LTS SP3 最新版本发布，`yum install` 安装 |
| umdk | 25.12.0-B138.oe2403sp3 | 从配套版本发布中获取 |
| obmm | 1.0-3.oe2403sp3 | 从配套版本发布中获取 |
| libummu | 1.0.4-1.oe2403sp3 | 从配套版本发布中获取 |
| libcdma | 1.0.4-4.oe2403sp3 | 从配套版本发布中获取 |
| ubutils | 1.0.2-7.oe2403sp3 | 从配套版本发布中获取 |
| ubctl | 1.0.3-5.oe2403sp3 | 从配套版本发布中获取 |
| ubs-engine | 1.0.1-1.oe2403sp3 | 从配套版本发布中获取（对应 ubse） |
| ubs-engine-client | 1.0.1-1.oe2403sp3 | 从配套版本发布中获取 |
| ubs-comm-lib | 1.0.0-32.oe2403sp3 | 从配套版本发布中获取 |
| ubs-mem-shmem | 1.0.0-14.oe2403sp3 | 从配套版本发布中获取（对应 ubsmd） |
| UBE | 2.10.0-openeuler24.03 | 从配套版本发布中获取 |
| UBM | 2.10.RC1-1 | 从配套版本发布中获取 |
| BIOS | Kunpeng Board 2.16.0.1.B001 | 从配套版本发布中获取 |

编译期依赖如[**表 2** 编译期依赖](#编译期依赖)所示。

**表 2** 编译期依赖<a id="编译期依赖"></a>

| 依赖 | 用途 | 获取方式 |
| --- | --- | --- |
| `cJSON` | 解析 `hlc_config.json` | 缺失时由 `build.sh` 自动下载 1.7.19 到 `third_party/cJSON` |
| `googletest` | 单元测试 | 缺失时由 `build.sh ut` 自动下载 1.17.0 到 `third_party/googletest` |
| `libboundscheck` | 内存与字符串接口 | 由 `build.sh` 自动下载 v1.1.16 并构建为静态库 `third_party/libboundscheck/lib/libboundscheck.a` |
| `numa` | NUMA 绑核检查 | 系统包 `numactl-devel` |
| `readline` | `hlcperf` 的交互式命令行 | 系统包 `readline-devel`（运行时需要 `readline` 库） |
| `rpm-build` | 生成 rpm 安装包 | 系统包 `rpm-build` |

`build.sh` 按需下载 cJSON 和 libboundscheck，仅在执行 `ut` 时按需下载 googletest。cJSON 和 googletest 下载后会校验 SHA-256，校验失败会终止构建。

安装系统依赖：

```bash
sudo yum install -y cmake make gcc gcc-c++ rpm-build \
  numactl-devel readline-devel git curl tar
```

## 编译构建

### 获取源码

```bash
git clone <HLC仓库地址> HLC-BK
cd HLC-BK
```

### 编译选项说明

`build.sh` 支持以下参数。`debug`、`nolat`、`asan` 和 `all` 不可同时指定。

| 参数 | 说明 | 默认值 |
| --- | --- | --- |
| 无参数 | 编译 Release 版本（仿真场景，不开启 `LS64`） | 默认 |
| `debug` | 编译 Debug 版本（`CMAKE_BUILD_TYPE=Debug`，开启 `-g -ggdb -ftrapv`） | 关 |
| `nolat` | 关闭时延统计（`-DLATENCY_DISABLE`），降低打点开销 | 关 |
| `asan` | 开启 AddressSanitizer / UBSan（`-DUSE_ASAN=True`） | 关 |
| `physical` 或 `ls64` | 物理机场景，追加 `-DLS64=1`，编译选项为 `-march=armv8.7-a+sve` | 关 |
| `all` | 依次编译 Debug、nolat、Release、asan 的物理机与仿真两种版本 | 关 |
| `rpm` | 追加 `-DHLC_SKIP_RPATH=1`，编译完成后调用 `package/rpm/hlc_pack.sh` 生成 rpm | 关 |
| `deb` | 编译完成后调用 `package/deb/hlc_pack_deb.sh` 生成 deb | 关 |
| `ut` | 编译并执行单元测试（GTest），使用 `lcov` 和 `genhtml` 生成覆盖率报告 | 关 |

`build.sh` 每次执行都会先删除 `build/` 目录再重新配置。打包时，物理机与仿真版本的安装包分别输出到 `output/ub-physical/<type>` 和 `output/ub-sim/<type>`。

打包版本号可通过环境变量 `HLC_VERSION` 指定，默认值为 `1.2.0`。例如：`HLC_VERSION=1.2.1 bash build.sh rpm`。

### 编译步骤

1. 编译发行版本。

```bash
bash build.sh
```

2. 编译产物位于 `build/my_pkg_root`。

```text
build/my_pkg_root/
├── lib/libhlc.so
├── bin/hlcperf
└── bin/hlctool
```

3. 物理机场景编译。

```bash
bash build.sh physical
```

4. 编译关闭时延打点的发行版本。其他周期统计仍由 `stat_printf_switch` 控制。

```bash
bash build.sh nolat
```

5. 单元测试。

```bash
bash build.sh ut
```

单元测试会先生成仓库根目录的 `test_detail.xml`，再由脚本移动到 `result/` 目录；覆盖率页面（`genhtml` 产物）也输出到 `result/`。

## 安装软件

### 生成安装包

方式一：编译时直接打包（推荐）。

```bash
bash build.sh rpm            # 发行版本 rpm，输出到 output/ub-sim/release/
bash build.sh physical rpm   # 物理机发行版本 rpm，输出到 output/ub-physical/release/
bash build.sh deb            # deb 包，输出到 output/ub-sim/release/
```

方式二：完成编译后单独打包。

```bash
cd package/rpm
bash hlc_pack.sh            # 或 bash hlc_pack.sh physical
```

以默认版本的 Release RPM 为例，源码打包产物如下。部分环境会在 HLC 包的发行号后附加系统标识。

```text
BoostKit-HLC-1.2.0-1.aarch64.rpm
BoostKit-HLC-debuginfo-1.2.0-1.aarch64.rpm
BoostKit-HLCperf-1.2.0-1.aarch64.rpm
```

### 完整性校验

为防止软件包在传递或存储过程中被篡改，请从鲲鹏下载中心同时下载对应的数字签名文件，并按华为提供的签名验证指南对安装包做 PGP 数字签名校验。

- 校验失败时不要使用该软件包。
- 安装或升级前同样需要先完成签名校验。

### 安装HLC

在安装包所在目录执行以下命令，请按实际文件名替换示例中的包名。

```bash
rpm -ivh BoostKit-HLC-1.2.0-1.aarch64.rpm
rpm -ivh BoostKit-HLCperf-1.2.0-1.aarch64.rpm
```

安装完成后目录结构与权限如[**表 3** 安装目录](#安装目录)所示。

**表 3** 安装目录<a id="安装目录"></a>

| 路径 | 内容 | 权限 |
| --- | --- | --- |
| `/opt/hlc/lib/libhlc.so` | HLC 主库 | 550 |
| `/opt/hlc/bin/hlc` | LD_PRELOAD 启动脚本 | 550 |
| `/opt/hlc/bin/hlcperf` | 压测工具（随 `BoostKit-HLCperf` 安装） | 550 |
| `/opt/hlc/bin/hlctool` | 共享内存测试工具 | 550 |
| `/opt/hlc/conf` | 配置目录 | 750 |
| `/opt/hlc/conf/hlc_config.json` | 配置文件 | 640 |
| `/opt/hlc/run` | 运行统计文件输出目录 | 770 |
| `/opt/hlc/tmp` | 文件锁目录 | 2775 |
| `/opt/hlc/dump` | 数据面报文 dump 目录 | 750 |

上述路径的属主均为 `hlc:hlc`，`/opt/hlc` 本身权限为 770。安装时若 `hlc` 用户组与用户不存在会自动创建。

### 配置文件说明

配置文件路径：`/opt/hlc/conf/hlc_config.json`。支持使用环境变量 `HLC_CONFIG_PATH` 选择指定的配置文件，值为包含文件名的路径，建议使用绝对路径。例如，为两个业务进程分别指定配置：

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json /opt/hlc/bin/hlc ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json /opt/hlc/bin/hlc ./app_b
```

不同进程可选择不同文件，也可共用同一文件；单个进程一次只加载一份完整配置，不做多文件合并或运行时热更新。不同配置文件不代表通信资源自动隔离，相互通信的进程仍需保持相关协议、端口及共享资源参数兼容。

各配置项详细说明请参见[配置说明书](hlc_configuration_description.md)。

### 用户权限配置

HLC 运行时依赖 ubse 与 ubsmd 两个后台服务，使用 HLC 加速的用户需要同时拥有 `hlc`、`ubse`、`ubsmd` 用户组权限。

1. 检查当前用户权限。

```bash
groups <用户名>
```

回显中同时包含 `hlc`、`ubse`、`ubsmd` 即满足要求，例如：

```text
hlc_test_A : hlc_test_A ubsmd ubse hlc
```

2. 缺少用户组时执行以下命令补充。

```bash
sudo usermod -a -G ubsmd <用户名>
sudo usermod -a -G ubse <用户名>
sudo usermod -a -G hlc <用户名>
```

3. 修改 `/etc/ubse/ubse_auth_default.conf`，在 `[auth.user.default]` 节中增加该用户。

```text
[auth.user.default]
ubsmd = default_ubsm
ubs-scheduler = default_op
matrixplugin = default_k8s
hlc_test_A = default_ubsm
```

4. 重启 ubse 服务使配置生效。

```bash
sudo systemctl restart ubse.service
```

HLC 通过 Linux 有效用户组 ID（egid）控制访问权限，只有主用户组 ID 相同的进程才能通过 HLC 互通。多个独立业务同时使用 HLC 时，建议为每个业务分配独立的用户与主用户组。

### 多业务权限隔离

以用户组 `hlc_test`、通信用户 `hlc_test_A` 与 `hlc_test_B` 为例，在节点 A 与节点 B 上的典型配置方式如下。**不同节点之间的进程若要通过 HLC 通信，主用户组 ID 必须相同**，因此创建用户组时要显式指定相同的 gid。

1. 在节点 A 与节点 B 上分别创建用户组，显式指定相同的 gid。

```bash
sudo groupadd -g 2001 hlc_test
```

2. 在节点 A 与节点 B 上分别创建属于该用户组的通信用户。

```bash
sudo useradd -g hlc_test -m hlc_test_A
sudo useradd -g hlc_test -m hlc_test_B
```

也可以把已有用户改为该主用户组。

```bash
sudo usermod -g hlc_test hlc_test_A
sudo usermod -g hlc_test hlc_test_B
```

3. 按前述步骤为这些用户补充 `ubse`、`ubsmd`、`hlc` 附加组，并在 `ubse_auth_default.conf` 中增加认证条目。

### 安全加固建议

HLC 仅对超节点内部流量加速，并将超节点整体视为信任域，建议实施以下措施。

1. **避免用 root 用户运行 HLC 加速业务**，改用专用的普通用户。
2. 电组网内管理员权限归一，定时修改登录凭据。
3. 控制 `/opt/hlc` 目录属主与权限，禁止普通用户写 `lib` 与 `conf` 目录。
4. 数据面 dump 文件含原始报文，仅在定位问题时开启，并限制 `dump_path` 目录的访问权限。
5. 合理配置 `white_list` / `black_list`，限制可参与加速的对端地址与端口。
6. 定期检查 `/var/log/messages` 中的 `HLC` 日志，关注异常断链与权限失败记录。

## 使用 HLC 加速

在启动进程时使用 `LD_PRELOAD` 的方式加载 HLC 库即可完成加速，建议直接使用 HLC 提供的加速脚本，使用方式如下。

```bash
taskset -c [cpu核] /opt/hlc/bin/hlc [待加速的应用]
```

此处 `taskset -c [cpu核]` 用于优化性能。

需要保证 HLC 有至少一个独占 CPU。若多个进程均需要使用 HLC，需要绑定到不同的隔离核。若待加速应用本身占用 CPU 较多，需要在其 CPU 需求基础上增加一个核。

原因如下。

由于 Hlcperf 及其核心实现 HLC 采用用户态轮询方式通信，必然会导致其运行过程中（如执行 send、recv、rtt 等）需要占满一个 CPU 核。

需要避免以下常见异常情况。

- 避免多个加速进程绑定到同一个核运行时，彼此之间存在严重竞争，导致进程卡死或运行慢。
- `numactl -C` 接受 CPU 编号列表。若按 NUMA 节点绑定 CPU，请使用 `numactl -N`。

## 常用命令

日常运维与问题定位常用命令如[**表 4** 常用命令](#常用命令表)所示。

**表 4** 常用命令<a id="常用命令表"></a>

| 操作 | 命令 |
| --- | --- |
| 查看共享内存（IPC 后端） | `ls -l /dev/shm` |
| 查看共享内存（UBS 后端） | `ubsectl display memory -t borrow_detail` |
| 清理残留共享内存（IPC 后端） | 确认相关进程已退出后，删除HLC残留文件，如 `rm /dev/shm/HLC_127.0.0.1:50010_LISTENER` |
| 查看 HLC 日志 | `cat /var/log/messages \| grep HLC` |
| 查看 ubse 日志 | `cat -t /var/log/ubse/ubse.log` |
| 查看 beiming ubsmd 日志 | `cat -t /var/log/ubsm/ubsmd.log` |
| 查看配置文件 | `vim /opt/hlc/conf/hlc_config.json` |

## 数据dump（tcpdump）功能

数据 dump 功能可将 HLC 的 TCP、UDP 业务收发数据保存为 `.pcap` 文件。联调或排查收发问题时，可用 `tcpdump` 或 Wireshark 查看源地址、目的地址、端口及报文内容。该功能默认关闭。使用前请确认已部署支持数据 dump 的 HLC 版本，并在查看文件的机器上准备好 `tcpdump`。

HLC 仅提供通信数据 dump 功能，用户需自行保证数据安全与合规，建议仅用于调试目的。

### 开启数据 dump

1. 准备输出目录。默认目录 `/opt/hlc/dump` 已在 HLC 安装时自动创建。若想写入其他目录，需手动创建并修改 `dump_path`。请确保运行 HLC 的用户能够访问并写入所选目录。

```bash
mkdir -p -m 0700 [指定目录]
```

2. 在 HLC 启动时实际读取的 JSON 配置文件中，将 `dump_enable` 设为 1。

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

3. 按原有方式重启要采集的 HLC 业务进程，执行一次业务收发，然后检查输出目录（若修改过 `dump_path`，请替换路径）。

```bash
ls -lh /opt/hlc/dump
```

4. 发送数据记录在 `tx_<进程号>_<序号>.pcap`，接收数据记录在 `rx_<进程号>_<序号>.pcap`，例如 `tx_12345_00000.pcap`。**有对应方向的数据记录后才创建文件，仅建立连接不会生成空文件。**

如果收发后没有生成文件，请确认：修改的是实际加载的配置、开关已开启、目录可写，并检查 HLC 日志中是否有数据 dump 配置或写文件错误。

### 查看与关闭数据 dump

生成的文件支持用 `tcpdump` 或 Wireshark 直接打开：

```bash
tcpdump -r /opt/hlc/dump/tx_<pid>_<seq>.pcap
```

关闭时将 `dump_enable` 改为 0，按原有方式重启 HLC 即可。关闭后不再生成新的记录，**已有文件不会自动删除**。
## 卸载 HLC

执行以下命令，卸载 HLC。

```bash
rpm -e BoostKit-HLCperf
rpm -e BoostKit-HLC
```

## 常见问题

### 建链场景常见问题

#### 共享内存创建失败

**问题现象**：建链时共享内存创建失败。

**解决方法**：

1. 查看 HLC 日志，确认是共享内存未被清理导致创建失败。
2. 查询共享内存，等待其引用降为零（即 `borrow_node` 为空）并清理完成，回显 `INFO: The borrow detail information is empty` 后，再重新建链即可成功。

```bash
ubsectl display memory -t borrow_detail
```

#### 双端均设置为 nonblock 导致建链失败

**问题现象**：通信两端都设置为 `nonblock` 时建链失败。

**解决方法**：服务端先执行 `listen`。若 `accept` 返回 `-1` 且 `errno` 为 `EAGAIN`，待监听 fd 可读后重试。客户端 `connect` 返回 `-1` 且 `errno` 为 `EINPROGRESS` 时，可通过 `getsockopt` 查询 `SO_ERROR` 获取建链结果。

#### 建链超时、共享内存未删除

**问题现象**：建链超时、等待对端超时，共享内存未删除。

**解决方法**：适当增大配置文件中与建链超时、资源清理等待相关的配置项取值。建链超时对应 `connect_timeout`（单位秒，取值范围 10 ~ 30）。

### 断链场景常见问题

#### 一端断链后另一端 fd 没有删除

**问题现象**：一端断链后，另一端的 fd 没有立即删除。

**答复**：这是当前的设计策略——一端断链后对端状态被设置为不可用，但不会立刻删除 fd，链路资源由后续的断链流程或心跳超时清理。应用仍需调用 `close` 释放本端 fd。

### 收发场景常见问题

#### epoll/ET 下服务端没有 recv 就绪提示

**问题现象**：epoll/ET 模式下，非阻塞客户端发送 `send` 请求后，服务端没有收到需要 `recv` 的就绪提示。

`hlcperf` 的 epoll 模式自动完成accept，无需重复输入 `accept` 命令，否则会导致 fd 未被 epoll 记录。普通应用收到监听 fd 的可读事件后，需调用 `accept`，再将返回的通信 fd 注册到 epoll。

#### send/recv 超出 buffer 长度仍然成功

**问题现象**：`send`/`recv` 的数据超出 buffer 长度时调用仍然返回成功。

**解决方法**：TCP 按字节流收发。若一次 `recv` 未收完数据，请按实际返回的字节数继续读取。设置 `nonblock` 不会改变接收缓冲区大小。

#### 接收端不接收时 send 大量数据失败

**答复**：即使接收端不接收数据，发送端 `send` 仍可向共享内存写入。写入前会计算本次写入所需空间，若共享内存中剩余可写空间不小于该需求则写入成功。空间不足时，TCP 阻塞发送会等待，非阻塞发送或等待超时会返回 `-1`，并将 `errno` 设为 `EAGAIN`。这是共享内存环形缓冲的固有行为，需通过增大 `data_queue_size` 或控制收发速率来匹配业务。

### 其他问题

#### HLC 是否支持在 TrustRuntime 下运行

**答复**：HLC 支持在 TrustRuntime 下运行，但会造成 HLC 时延性能劣化。部署流程请参考 openEuler 社区的信任环开源实践《TrustRuntime 使用指南》。

## 修订记录

| 发布日期 | 修订记录 |
| --- | --- |
| 2026-12-30 | 第一次正式发布。 |
