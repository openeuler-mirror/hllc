Copyright (c) 2026 Huawei Technologies Co., Ltd.

This work (HLC 配置说明书) is licensed under the Creative Commons Attribution 4.0 International License (CC BY 4.0).
To view a copy of this license, visit https://creativecommons.org/licenses/by/4.0

# 配置说明书

## 配置文件说明

配置文件路径：`/opt/hlc/conf/hlc_config.json`。支持使用环境变量 `HLC_CONFIG_PATH` 选择指定的配置文件，值为包含文件名的路径，建议使用绝对路径。例如，为两个业务进程分别指定配置：

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json /opt/hlc/bin/hlc ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json /opt/hlc/bin/hlc ./app_b
```

不同进程可选择不同文件，也可共用同一文件；单个进程一次只加载一份完整配置，不做多文件合并或运行时热更新。不同配置文件不代表通信资源自动隔离，相互通信的进程仍需保持相关协议、端口及共享资源参数兼容。

`infra`、`mpa`、`ubr` 和 `shm` 表中的默认值为随包配置值。请基于随包配置文件修改，保留表中未列出的字段。`dump` 段可省略。

## infra配置项

`infra` 段控制时延统计、日志与绑核，配置项如[**表 1** infra配置项](#infra配置项)所示。

**表 1** infra配置项<a id="infra配置项"></a>

|配置项|类型|取值范围|默认值|说明|
|--|--|--|--|--|
|`latency_stat_num`|整数|1 ~ 1048576|1024|每条任务统计的时延最大数。|
|`hlc_log_level`|整数|0 ~ 3|0|0 为 info，1 为 warn，2 为 error，3 关闭日志。|
|`stat_printf_switch`|整数|0 ~ 1|0|统计信息打印开关，0 为关，1 为开。|
|`stat_printf_cycle`|整数|1 ~ 300|5|统计信息打印周期，单位秒。|
|`timer_cpu_cores`|整数数组|不与主进程绑相同核心|`[1, 2, 3]`|Timer 模块绑核核心。|
|`bind_numa`|整数|-1 或本机有效 NUMA 节点号|-1|共享内存的 NUMA 亲和性。|

### latency_stat_num

**配置作用**

每条任务统计的时延最大数。统计时延开关打开时，该值决定打印哪类时延数据：

- `latency_stat_num` > 10000：仅打印全量时延数据。
- `latency_stat_num` <= 10000：会打印 avg、p50 等统计时延数据以及全量时延数据。

**配置建议**

该配置不影响主要任务性能。保持默认 1024 即可；需要全量数据时可调整，注意上述打印行为的切换点。

### hlc_log_level

**配置作用**

日志等级 0、1、2、3 分别对应 info、warn、error 和关闭日志。

**配置建议**

按需要在问题定位与日志量之间权衡：定位问题时用更低的等级以获取更多信息，生产环境用更高的等级以减少日志量。

### stat_printf_switch 与 stat_printf_cycle

**配置作用**

统计信息打印开关，0 为关，1 为开。`stat_printf_switch` 为 1 时，HLC 按 `stat_printf_cycle` 的周期输出统计信息到 `/opt/hlc/run`。

**配置建议**

本配置项不影响主要任务性能，压测和问题定位时开启即可，周期按观测粒度与开销折中。

### timer_cpu_cores

**配置作用**

Timer 模块绑核核心，即 HLC 后台定时器线程绑定的核。

默认配置中业务核与后台 timer 核位于不同的 NUMA Node 与 cluster。后台 timer 核每隔固定时间唤醒并访问部分与业务线程共享的数据，会导致业务核的 cache 失效；由于后台 timer 是固定周期唤醒，**在低 IOPS 场景下对 RTT 时延影响更明显**。

**配置建议**

- 取值不能和主进程绑定的核相同。
- **在低 IOPS 场景建议把进程业务核和 timer 核配置到同一 CPU cluster 内**，从而避免 cache 失效。
- 建议用 `taskset -c` 绑核，并保证 HLC 至少有一个独占 CPU；多个加速进程需要绑定到不同的隔离核。

### bind_numa

**配置作用**

使用 UBS 后端时，`-1` 表示优先选择当前 CPU 所在的 NUMA 节点，显式指定时请使用本机有效的节点号。

**配置建议**

该配置项影响 send、recv 性能。多 NUMA 机器上应与业务线程所在的 NUMA 节点一致；不确定时保持 -1。

## mpa配置项

`mpa` 段决定哪些通信进入 HLC、端口如何分配以及多路复用等待策略，配置项如[**表 2** mpa配置项](#mpa配置项)所示。

**表 2** mpa配置项<a id="mpa配置项"></a>

|配置项|类型|取值范围|默认值|说明|
|--|--|--|--|--|
|`hlc_protocol`|整数|0 ~ 3|3|hlc 加速协议，0 为 none，1 为 tcp，2 为 udp，3 为 tcp&udp。|
|`hlc_tcp_port`|二维数组|1025 ~ 65535，支持多个区间配置|`[[50000, 51023]]`|tcp 支持的区间。|
|`hlc_udp_port`|二维数组|1025 ~ 65535，支持多个区间配置|`[[50000, 51023]]`|udp 支持的区间。|
|`hlc_random_port`|区间|1025 ~ 65535，不和 `hlc_tcp_port`/`hlc_udp_port` 重叠|`[60000, 61023]`|随机端口区间。|
|`reuse_ports`|整数数组|`hlc_udp_port` 配置范围内|`[]`|udp 复用端口。|
|`max_reuse_times`|整数|1 ~ 2|1|端口最大复用次数。|
|`white_list`|字符串数组|合法 IP 地址|`[]`|ip 白名单。|
|`white_list_switch`|整数|0 ~ 1|0|白名单开关，0 为关，1 为开。|
|`black_list`|字符串数组|合法 IP 地址|`[]`|ip 黑名单。|
|`black_list_switch`|整数|0 ~ 1|0|黑名单开关，0 为关，1 为开。|
|`black_list_ports`|整数数组|0 ~ 65535|`[]`|端口黑名单。|
|`ip`|字符串|合法 IP 地址，建议配置为本机网口 ip|`127.0.0.1`|本端网口 IP（虚拟 IP）。|
|`min_remote_ip`|字符串|需包含本端 ip 地址|`127.0.0.1`|HLC 支持的远端最小 ip。|
|`max_remote_ip`|字符串|需包含本端 ip 地址|`127.0.0.100`|HLC 支持的远端最大 ip。|
|`min_remote_multicast_ip`|字符串|合法 IP 地址|`225.0.0.1`|udp 组播支持的远端最小 ip。|
|`max_remote_multicast_ip`|字符串|合法 IP 地址|`225.0.0.100`|udp 组播支持的远端最大 ip。|
|`muxer_spin_usec`|整数|1 ~ 2147483647|32|I/O 多路复用在阻塞模式下的自旋轮询时间。|
|`muxer_max_usleep`|整数|0 ~ 2147483647|0|io 多路复用在阻塞模式下的最大 sleep 阻塞时间。|
|`nonblock_connect_cpu_cores`|整数数组|不与主进程绑相同核心|`[1, 2, 3]`|非阻塞链接线程使用的 CPU 核。|

### hlc_protocol

**配置作用**

hlc 加速协议，0 为 none，1 为 tcp，2 为 udp，3 为 tcp&udp。

**配置建议**

按业务实际使用的协议配置。

### hlc_tcp_port 与 hlc_udp_port

**配置作用**

tcp 与 udp 支持的区间，取值范围 1025 ~ 65535，支持多个区间配置。

**配置建议**

**需保证此项配置在每端都一致。**

### hlc_random_port

**配置作用**

随机端口区间，取值范围 1025 ~ 65535，不能和 `hlc_tcp_port` / `hlc_udp_port` 重叠。

**配置建议**

**需保证此项配置在每端都一致。**

### reuse_ports 与 max_reuse_times

**配置作用**

`reuse_ports` 为 udp 复用端口，取值必须在 `hlc_udp_port` 配置范围内；`max_reuse_times` 为端口最大复用次数，取值范围 1 ~ 2。

**配置建议**

本配置项影响性能。仅在业务需要端口复用时配置。

### 黑白名单

**配置作用**

`white_list` / `black_list` 为 ip 白名单与黑名单，取值为合法 IP 地址；`white_list_switch` / `black_list_switch` 为对应开关，0 为关、1 为开；`black_list_ports` 为端口黑名单，取值在 0 ~ 65535 之间。

**配置建议**

按业务安全需求配置开关与名单内容。

### ip、min_remote_ip、max_remote_ip

**配置作用**

`ip` 为本端网口 IP（虚拟 IP），建议配置为本机网口 ip；`min_remote_ip` / `max_remote_ip` 为 HLC 支持的远端最小 / 最大 ip，需包含本端 ip 地址。

**配置建议**

- 各端的 `ip` 填写各自的本地地址。
- `min_remote_ip` 和 `max_remote_ip` 指定的范围应覆盖通信双方，**建议此项配置在每端都一致**。
- 本配置项影响 udp sendto 性能。

### min_remote_multicast_ip 与 max_remote_multicast_ip

**配置作用**

起止地址必须为 IPv4 组播地址，含首尾最多 255 个。组播地址数 × UDP 端口总数（含随机端口段）× 8 不得超过 4,194,304。

**配置建议**

- **需保证此项配置在每端都一致**，且 max、min 在同一子网。
- 组播地址范围越大，每个 UDP 套接字为目标地址表预分配的内存越多，**本配置项影响 udp sendto 性能**。

### muxer_spin_usec 与 muxer_max_usleep

**配置作用**

`muxer_spin_usec` 为 I/O 多路复用在阻塞模式下的自旋轮询时间，取值范围 1 ~ 2147483647；`muxer_max_usleep` 为 io 多路复用在阻塞模式下的最大 sleep 阻塞时间，取值范围 0 ~ 2147483647。

**配置建议**

按 CPU 预算在自旋与休眠之间权衡。

### nonblock_connect_cpu_cores

**配置作用**

非阻塞链接线程使用的 CPU 核。

**配置建议**

不与主进程绑相同核心。

## ubr配置项

`ubr` 段控制共享内存传输层的队列大小、超时与心跳，配置项如[**表 3** ubr配置项](#ubr配置项)所示。

**表 3** ubr配置项<a id="ubr配置项"></a>

|配置项|类型|取值范围|默认值|说明|
|--|--|--|--|--|
|`data_queue_size`|整数|4 ~ 128，4 的整数倍|4|单个 Data 或 Meta 共享对象的大小，单位 MiB。|
|`tail_update_after_read`|整数|1 ~ 1024|8|dataQ 长度与触发更新 tail 时读取的数据量之间比例。|
|`flying_io_timeout`|整数|1 ~ 30|1|ST/LD 指令的 flying_io 时间，单位秒。|
|`event_queue_timer_interval`|整数|1 ~ 1000，需小于 `disconnect_timeout` * 1000 |10|断链时查询 eventQ 状态定时器时间，单位毫秒。|
|`connect_timeout`|整数|10 ~ 30|10|建链超时时间，单位秒。|
|`disconnect_timeout`|整数|1 ~ 30|1|断链超时时间，单位秒。|
|`ubr_max_managed_num`|整数|1 ~ 1024|1024|UBR_Mgr 管理的 UB_TRX 最大数量。|
|`ubr_max_listener_num`|整数|1 ~ 1024|16|UBR_Mgr 管理的 UBR_Listener 最大数量。|
|`heartbeat_timer_interval_sec`|整数|1 ~ 100|1|链路心跳检测后台任务的执行时间间隔。|
|`heartbeat_timer_retry`|整数|3 ~ 10|3|链路心跳故障重试次数。|
|`multiblock_send_package_size`|整数|0 ~ 2147483647|2048|通过“数控分离”模式发送的最小数据包大小。|

### data_queue_size

**配置作用**

`data_queue_size` 以 MiB 为单位，必须是 4 的整数倍。每端为一条连接分别申请 Data 和 Meta 两个共享对象。两端均配置为 4 时，四个对象合计申请 16 MiB。

使用 UBS 后端时，底层实际内存占用还受 `/etc/ubse/ubse.conf` 中 `obmm.memory.block.size` 指定的分配粒度影响。

- `obmm.memory.block.size` > `data_queue_size` 时，申请的共享内存大小为 `obmm.memory.block.size`。例如 `obmm.memory.block.size=128`、`data_queue_size=4`，单个对象实际申请 128MB。
- `obmm.memory.block.size` <= `data_queue_size` 时，单个对象申请的共享内存大小为 `data_queue_size`。

HLC 将 UB-Mem 以 RingBuffer 方式循环使用，并通过本配置项调整其大小。

**配置建议**

- 默认最小值 4MB 适用于证券小包场景（报文在几百字节内），其他场景需要针对性评估影响。
- 单段 RingBuffer 的大小会影响使用过程中的 cache hit rate 与 dTLB hit rate。内存较大时需要的 TLB 表项更多，而 TLB 空间有限，会导致严重的 dTLB cache miss，使时延增加；反之减少 TLB miss 有助于降低时延、提高稳定性。
- RingBuffer 容量增加会改善因空间不足导致的停顿时间与次数（还受 `tail_update_after_read` 阈值影响），在一定程度上能提高单生产单消费业务模型的吞吐。
- 综合来看，`data_queue_size` 对业务时延及吞吐有较大影响。在包大小 256Byte 场景下，随着 `data_queue_size` 增加，时延会增大 10% ~ 20%（仅供参考，需根据实际包大小、包率综合评估调整）。

不同 `data_queue_size` 下的时延基线（iops=10000，256Byte 报文）如[**表 4** data_queue_size时延基线](#data_queue_size时延基线)所示。

**表 4** data_queue_size时延基线<a id="data_queue_size时延基线"></a>

|data_queue_size（MB）|avg（ns）|p50（ns）|p99（ns）|
|--|--|--|--|
|4|541|535|695|
|8|547|540|685|
|16|546|535|690|
|32|629|625|760|
|64|626|625|745|
|128|631|635|750|

数据表明，容量从 4MB 增大到 16MB 时时延基本持平，32MB 以上时 P50 明显抬升约 90ns，与此前所述 dTLB miss 增加的机理一致。实际数值以现网实测为准。

### tail_update_after_read

**配置作用**

dataQ 长度与触发更新 tail 时读取的数据量之间比例，取值范围 1 ~ 1024。

**配置建议**

- 本配置项影响 send、recv 性能，除数越大，通常回写越频繁。取 1 时门限等于队列容量。

### flying_io_timeout

**配置作用**

ST/LD 指令的 flying_io 时间，单位秒，取值范围 1 ~ 30。

**配置建议**

该值影响断链后异步清理资源的等待时间和共享内存重试周期。

### connect_timeout 与 disconnect_timeout

**配置作用**

`connect_timeout` 为建链超时时间，单位秒，取值范围 10 ~ 30；`disconnect_timeout` 为断链超时时间，单位秒，取值范围 1 ~ 30。

**配置建议**

均不影响正常建链、断链性能。

### event_queue_timer_interval

**配置作用**

断链时查询 eventQ 状态定时器时间，单位毫秒，取值范围 1 ~ 1000。

**配置建议**

影响断链性能。建议设置为 1 ~ 999 毫秒。**查询周期应小于断链超时时间**，即 `event_queue_timer_interval < disconnect_timeout × 1000`。

### ubr_max_managed_num 与 ubr_max_listener_num

**配置作用**

`ubr_max_managed_num` 为 UBR_Mgr 管理的 UB_TRX 最大数量，取值范围 1 ~ 1024；`ubr_max_listener_num` 为 UBR_Mgr 管理的 UBR_Listener 最大数量，取值范围 1 ~ 1024。

**配置建议**

本配置项不影响性能。

### 心跳相关

**配置作用**

`heartbeat_timer_interval_sec` 为链路心跳检测后台任务的执行时间间隔，取值范围 1 ~ 100；`heartbeat_timer_retry` 为链路心跳故障重试次数，取值范围 3 ~ 10。

**配置建议**

本配置项不影响性能。

## shm配置项

`shm` 段选择共享内存后端，配置项如[**表 5** shm配置项](#shm配置项)所示。

**表 5** shm配置项<a id="shm配置项"></a>

|配置项|类型|取值范围|默认值|说明|
|--|--|--|--|--|
|`shm_type`|整数|1、2|2|1 为 IPC，2 为 UBS。|
|`shm_wr_delay_comp_switch`|整数|0 ~ 1|0|shm 接力 flag 开关，0 为接力模式，1 为非接力模式。|

### shm_type

**配置作用**

1 为本机 IPC，2 为 UBS。配置为 0 会导致初始化失败。其他非法整数值会触发告警并回退到 IPC。

**配置建议**

本配置项不影响性能。生产环境使用 2（UBS）。

### shm_wr_delay_comp_switch

**配置作用**

shm 接力 flag 开关，0 为接力模式，1 为非接力模式。

**配置建议**

本配置项不影响性能。

## dump配置项

`dump` 段控制数据面报文抓包，配置项如[**表 6** dump配置项](#dump配置项)所示。

**表 6** dump配置项<a id="dump配置项"></a>

|配置项|类型|取值范围|默认值|说明|
|--|--|--|--|--|
|`dump_enable`|整数|0 ~ 1|0|数据 dump 开关，0 或 1。|
|`dump_path`|字符串|非空目录路径，启用时须已存在且可写|`/opt/hlc/dump`|PCAP 文件输出目录。|
|`dump_flush_interval_us`|整数|1 ~ 2147483|1000|Timer 检查是否需要落盘的周期，单位微秒。|
|`dump_max_file_bytes`|整数|1048576 ~ 2147483647|1073741824|单文件最大限制，单位字节。|
|`dump_cpu_cores`|整数数组|不与主进程绑相同核|`[]`|后台写文件线程绑核核心。|

### dump_enable

**配置作用**

数据 dump 开关，0 或 1。

**配置建议**

本配置项影响 send、recv 性能。仅在问题定位时开启。

### dump_path

**配置作用**

PCAP 文件输出目录，需为非空目录路径，启用时须已存在且可写。

**配置建议**

本配置项不影响性能。

### dump_flush_interval_us 与 dump_max_file_bytes

**配置作用**

`dump_flush_interval_us` 为 Timer 检查是否需要落盘的周期，单位微秒，取值范围 1 ~ 2147483；`dump_max_file_bytes` 为单文件最大限制，单位字节，取值范围 1048576 ~ 2147483647。

**配置建议**

本配置项不影响性能。

### dump_cpu_cores

**配置作用**

后台写文件线程绑核核心。

**配置建议**

不与主进程绑相同核。本配置项不影响性能。

## 环境变量

除配置文件外，HLC 支持使用环境变量 `HLC_CONFIG_PATH` 选择指定的配置文件，值为包含文件名的路径，建议使用绝对路径。

## 修订记录

| 发布日期 | 修订记录 |
| --- | --- |
| 2026-12-30 | 第一次正式发布。 |
