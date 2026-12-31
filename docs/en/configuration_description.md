# Configuration Description

This document describes the configuration file, including the configuration file path, environment variables, and usage and recommendations of configuration items such as `infra`, `mpa`, `ubr`, `shm`, and `dump`. It is intended for users who need to configure HLC.

## Configuration File Description

Configuration file path: `/opt/hlc/conf/hlc_config.json`. You can use the environment variable `HLC_CONFIG_PATH` to select a specific configuration file. The value is a path that contains the file name. You are advised to use an absolute path. For example, specify configuration files for two service processes as follows:

```bash
HLC_CONFIG_PATH=/opt/hlc/app_a.json ./app_a
HLC_CONFIG_PATH=/opt/hlc/app_b.json ./app_b
```

Different processes can use different configuration files or share the same file. A single process loads only one complete configuration at a time, without merging multiple files or performing hot updates at runtime. Using different configuration files does not automatically isolate communication resources; communicating processes must still ensure compatibility across related protocols, ports, and shared resource parameters.

## Configuration Items of infra

The `infra` section controls latency statistics, logging, and core binding. For details about the configuration items, see [**Table 1** infra configuration items](#infra-configuration-items).

**Table 1** infra configuration items<a id="infra-configuration-items"></a>

|Configuration Item|Type|Value Range|Default Value|Description|
|--|--|--|--|--|
|`latency_stat_num`|Integer|1 to 1048576|1024|Maximum number of latency measurements collected per task|
|`hlc_log_level`|Integer|0 to 3|0|Log level. 0: debug; 1: info; 2: warn; 3: error|
|`stat_printf_switch`|Integer|0 to 1|0|Statistics print switch. 0: disabled; 1: enabled|
|`stat_printf_cycle`|Integer|1 to 300|5|Statistics print interval, in seconds|
|`timer_cpu_cores`|Integer array|Not bound to the same core as the main process|`[1, 2, 3]`|Binds the timer module to CPU cores.|
|`bind_numa`|Integer|-1 to 3|-1|Binds shared memory to a NUMA node.|

### latency_stat_num

**Description**

Maximum number of latency measurements collected per task. When latency statistics printing is enabled, this value determines which latency data is printed:

- `latency_stat_num` > 10000: Prints full latency data only.
- `latency_stat_num` ≤ 10000: Prints statistical latency metrics (such as `avg` and `p50`) together with full latency data.

**Recommendation**

This configuration has no impact on the performance of major tasks. Keep the default value of `1024` in most cases; adjust it when full latency data is required, and note the threshold above.

### hlc_log_level

**Description**

Log level. The value can be `[0|1|2|3]`, corresponding to debug, info, warn, and error, respectively.

**Recommendation**

Balance between fault location and log volume as required: Use a lower level to obtain more information during fault location, and use a higher level in the production environment to reduce the log volume.

### stat_printf_switch and stat_printf_cycle

**Description**

Statistics print switch. 0: disabled; 1: enabled. When `stat_printf_switch` is set to 1, the HLC outputs statistics to `/opt/hlc/run` at the period specified by `stat_printf_cycle`.

**Recommendation**

This configuration has no impact on the performance of major tasks. Enable it during pressure tests and problem location. The period is a compromise between the observation granularity and overhead.

### timer_cpu_cores

**Description**

CPU cores bound to the timer module, that is, the cores bound to the background timer thread of HLC.

By default, application cores and background timer cores reside in different NUMA nodes and CPU clusters. Because the background timer wakes up periodically and accesses data shared with application threads, it causes cache invalidation on application cores. Because the timer wakes on a fixed cycle, **its impact on RTT latency is more pronounced under low-IOPS workloads**.

**Recommendation**

- The value must not overlap with the cores bound to the main process.
- **Under low-IOPS workloads, bind application cores and timer cores to the same CPU cluster** to avoid cache invalidation.
- Use `taskset -c` for CPU core binding, ensure HLC has at least one exclusive CPU core, and bind multiple acceleration processes to different isolated cores.

### bind_numa

**Description**

Binds shared memory to a NUMA node. The value `-1` indicates no binding.

**Recommendation**

This configuration affects the send and recv performance. On multi-NUMA systems, align it with the NUMA node of the application threads; keep `-1` if unsure.

## Configuration Items of mpa

The `mpa` section determines which traffic enters HLC, how ports are allocated, and the multiplexing wait policy. The configuration items are listed in [**Table 2** mpa configuration items](#mpa-configuration-items).

**Table 2** mpa configuration items<a id="mpa-configuration-items"></a>

|Configuration Item|Type|Value Range|Default Value|Description|
|--|--|--|--|--|
|`hlc_protocol`|Integer|0 to 3|3|HLC protocol. 0: none;1: TCP; 2: UDP; 3: TCP&UDP|
|`hlc_tcp_port`|Two-dimensional array|1025 to 65535. Multiple ranges can be configured.|`[[50000, 51023]]`|Range supported by TCP|
|`hlc_udp_port`|Two-dimensional array|1025 to 65535. Multiple ranges can be configured.|`[[50000, 51023]]`|Range supported by UDP|
|`hlc_random_port`|Range|1025 to 65535. The range cannot overlap with that of `hlc_tcp_port` / `hlc_udp_port`.|`[60000, 61023]`|Random port range|
|`reuse_ports`|Integer array|Within the range specified by `hlc_udp_port`|`[]`|UDP reuse ports|
|`max_reuse_times`|Integer|0 to 2|1|Maximum reuse count for a port|
|`white_list`|String array|Valid IP address|`[]`|IP address trustlist|
|`white_list_switch`|Integer|0 to 1|0|Trustlist switch. 0: off; 1: on|
|`black_list`|String array|Valid IP address|`[]`|IP address blocklist|
|`black_list_switch`|Integer|0 to 1|0|Blocklist switch. 0: off; 1: on|
|`black_list_ports`|Integer array|`hlc_min_port` to `hlc_max_port`|`[]`|Port blocklist|
|`ip`|String|Valid IP address. The IP address of a local network port is recommended.|`127.0.0.1`|Local network port IP address (virtual IP address)|
|`min_remote_ip`|String|Must include the local IP address.|`127.0.0.1`|Minimum remote IP address allowed by HLC|
|`max_remote_ip`|String|Must include the local IP address.|`127.0.0.100`|Maximum remote IP address allowed by HLC|
|`min_remote_multicast_ip`|String|Valid IP address|`225.0.0.1`|Minimum remote IP address allowed by UDP multicast|
|`max_remote_multicast_ip`|String|Valid IP address|`225.0.0.100`|Maximum remote IP address allowed by UDP multicast|
|`muxer_spin_usec`|Integer|1 to 2147483647|32|Spin-polling duration for I/O multiplexing in blocking mode|
|`muxer_max_usleep`|Integer|0 to 2147483647|0|Maximum sleep duration for I/O multiplexing in blocking mode|
|`nonblock_connect_cpu_cores`|Integer array|Not bound to the same core as the main process|`[1, 2, 3]`|CPU cores used by non-blocking connection threads|

### hlc_protocol

**Description**

HLC protocol. 0: none;1: TCP; 2: UDP; 3: TCP&UDP

**Recommendation**

Set this configuration item based on the protocol used by the application.

### hlc_tcp_port and hlc_udp_port

**Description**

Port ranges supported by TCP and UDP. The valid range is 1025 to 65535, and multiple ranges are supported.

**Recommendation**

**Ensure this configuration is identical on every peer.**

### hlc_random_port

**Description**

Random port range. The valid range is 1025 to 65535. The range cannot overlap with that of `hlc_tcp_port` / `hlc_udp_port`.

**Recommendation**

**Ensure this configuration is identical on every peer.**

### reuse_ports and max_reuse_times

**Description**

`reuse_ports` specifies UDP ports to reuse, and its values must fall within the range configured in `hlc_udp_port`. `max_reuse_times` specifies the maximum number of times a port can be reused, with a valid range of 0 to 2.

**Recommendation**

This configuration affects performance. Set it only when port reuse is required by the application.

### Trustlist and Blocklist

**Description**

`white_list` and `black_list` specify the IP address trustlist and blocklist, taking valid IP addresses. `white_list_switch` and `black_list_switch` enable or disable the corresponding lists: 0 for off and 1 for on. `black_list_ports` specifies the port blocklist, with values between `hlc_min_port` and `hlc_max_port`.

**Recommendation**

Configure the switches and list entries according to the security requirements of the application.

### ip, min_remote_ip, and max_remote_ip

**Description**

`ip` specifies the local network port IP address (virtual IP address), which is recommended to be set to the host network port IP address. `min_remote_ip` and `max_remote_ip` specify the minimum and maximum remote IP addresses supported by HLC, and the range must include the local IP address.

**Recommendation**

- **Ensure this configuration is identical on every peer**, and keep minimum and maximum remote IP addresses within the same subnet where possible (a span of no more than 255 addresses).
- This configuration affects the UDP sendto performance.

### min_remote_multicast_ip and max_remote_multicast_ip

**Description**

Minimum and maximum remote IP addresses supported for UDP multicast, taking valid IP addresses.

**Recommendation**

- **Ensure this configuration is identical on every peer**, and keep the minimum and maximum remote IP addresses within the same subnet.
- This configuration affects the UDP sendto performance.

### muxer_spin_usec and muxer_max_usleep

**Description**

`muxer_spin_usec` specifies the spin-polling duration for I/O multiplexing in blocking mode, with a valid range of 1 to 2147483647. `muxer_max_usleep` specifies the maximum sleep duration for I/O multiplexing in blocking mode, with a valid range of 0 to 2147483647.

**Recommendation**

Balance spinning and sleeping according to your CPU budget.

### nonblock_connect_cpu_cores

**Description**

CPU cores used by non-blocking connection threads

**Recommendation**

The value must not overlap with the cores bound to the main process.

## Configuration Items of ubr

The `ubr` section controls the queue size, timeout, and heartbeat of the shared memory transport layer. For details about the configuration items, see [**Table 3** ubr configuration items](#ubr-configuration-items).

**Table 3** ubr configuration items<a id="ubr-configuration-items"></a>

|Configuration Item|Type|Value Range|Default Value|Description|
|--|--|--|--|--|
|`data_queue_size`|Integer|4 to 128|4|Data queue size, in MB|
|`tail_update_after_read`|Integer|1 to 1024|8|Ratio of the data queue length to the data volume read before triggering a tail update|
|`flying_io_timeout`|Integer|1 to 30|1|In-flight I/O timeout for ST/LD instructions, in seconds|
|`event_queue_timer_interval`|Integer|1 to 1000, which must be less than the value of `disconnect_timeout`|10|Timer interval for querying the event queue status during disconnection, in milliseconds|
|`connect_timeout`|Integer|10 to 30|10|Connection timeout interval, in seconds|
|`disconnect_timeout`|Integer|1 to 30|1|Disconnection timeout interval, in seconds|
|`ubr_max_managed_num`|Integer|1 to 1024|1024|Maximum number of UB_TRXs managed by UBR_Mgr|
|`ubr_max_listener_num`|Integer|1 to 1024|16|Maximum number of UBR_Listeners managed by UBR_Mgr|
|`heartbeat_timer_interval_sec`|Integer|1 to 100|1|Execution interval for the background link heartbeat detection task|
|`heartbeat_timer_retry`|Integer|3 to 10|3|Number of retries for link heartbeat failure|
|`multiblock_send_package_size`|Integer|0 to 2147483647|2048|Minimum packet size sent in control/data plane separation mode|

### data_queue_size

**Description**

Shared memory size requested for a link, in MB. `obmm.memory.block.size` in `/etc/ubse/ubse.conf` defines the minimum allocatable shared memory granularity. Together, these two configuration items determine the actual allocated size:

- If `obmm.memory.block.size` is greater than `data_queue_size`, the allocated shared memory size is `obmm.memory.block.size`. For example, if `obmm.memory.block.size=128` and `data_queue_size=4`, the actual allocated size is 128 MB.
- If `obmm.memory.block.size` is less than or equal to `data_queue_size`, the allocated shared memory size is `data_queue_size`.

HLC uses UB-Mem as a ring buffer and adjusts its size with this configuration item.

**Recommendation**

- The default minimum value 4 MB fits small-packet securities workloads (packets within a few hundred bytes). Evaluate the impact specifically for other scenarios.
- The size of a single ring buffer segment affects cache hit rate and dTLB hit rate. A larger memory footprint requires more TLB entries. Given limited TLB capacity, this triggers severe dTLB misses and increases latency. Conversely, reducing TLB misses lowers latency and improves stability.
- Increasing the ring buffer size reduces stall duration and frequency caused by insufficient space (also affected by the `tail_update_after_read` threshold), which can improve throughput to some extent for single-producer, single-consumer application models.
- In conclusion, `data_queue_size` has a significant impact on application latency and throughput. For a 256-byte packet size, increasing `data_queue_size` raises latency by 10% to 20% (this range is for reference only; evaluate and adjust based on packet size and packet rate).

Latency baselines under different `data_queue_size` values (IOPS = 10000, 256-byte packets) are shown in [**Table 4** Latency baseline by data_queue_size](#latency-baseline).

**Table 4** Latency baseline by data_queue_size<a id="latency-baseline"></a>

|data_queue_size (MB)|avg (ns)|p50 (ns)|p99 (ns)|
|--|--|--|--|
|4|541|535|695|
|8|547|540|685|
|16|546|535|690|
|32|629|625|760|
|64|626|625|745|
|128|631|635|750|

The data shows that latency remains nearly flat from 4 MB to 16 MB, whereas p50 rises by about 90 ns at 32 MB and above, matching the dTLB miss mechanism described earlier. The actual values are subject to live network measurements.

### tail_update_after_read

**Description**

Ratio of the data queue length to the data volume read before triggering a tail update, with a valid range of 1 to 1024

**Recommendation**

This configuration affects the send and recv performance (performance tuning).

### flying_io_timeout

**Description**

In-flight I/O timeout for ST/LD instructions, in seconds, with a valid range of 1 to 30

**Recommendation**

This configuration has no impact on the disconnection performance.

### connect_timeout and disconnect_timeout

**Description**

`connect_timeout` specifies the connection timeout in seconds, with a valid range of 10 to 30. `disconnect_timeout` specifies the disconnection timeout in seconds, with a valid range of 1 to 30.

**Recommendation**

Neither of them affects the connection or disconnection performance.

### event_queue_timer_interval

**Description**

Timer interval for querying the event queue status during disconnection, in milliseconds, with a valid range of 1 to 1000. The value must be less than `disconnect_timeout`.

**Recommendation**

This configuration affects the disconnection performance. **The value must be less than the value of `disconnect_timeout`**. Otherwise, the disconnection query period is longer than the disconnection timeout interval.

### ubr_max_managed_num and ubr_max_listener_num

**Description**

`ubr_max_managed_num` specifies the maximum number of UB_TRXs managed by UBR_Mgr, with a valid range of 1 to 1024. `ubr_max_listener_num` specifies the maximum number of UBR_Listeners managed by UBR_Mgr, with a valid range of 1 to 1024.

**Recommendation**

This configuration does not affect performance.

### Heartbeat Configuration Items

**Description**

`heartbeat_timer_interval_sec` specifies the execution interval in seconds for the background link heartbeat detection task, with a valid range of 1 to 100. `heartbeat_timer_retry` specifies the retry count for link heartbeat failure, with a valid range of 3 to 10.

**Recommendation**

This configuration does not affect performance.

## Configuration Items of shm

The `shm` section selects the shared memory backend. For details about the configuration items, see [**Table 5** shm configuration items](#shm-configuration-items).

**Table 5** shm configuration items<a id="shm-configuration-items"></a>

|Configuration Item|Type|Value Range|Default Value|Description|
|--|--|--|--|--|
|`shm_type`|Integer|0, 1, 2|2|Shared memory type. 0: UB; 1: IPC; 2: UBS. Invalid values trigger a warning and fall back to 0.|
|`shm_wr_delay_comp_switch`|Integer|0 to 1|0|Shared memory relay flag. 0: relay mode; 1: non-relay mode.|

### shm_type

**Description**

Shared memory type. 0: UB; 1: IPC; 2: UBS. Invalid values trigger a warning and fall back to 0.

**Recommendation**

This configuration does not affect performance. Use value 2 (UBS) in production environments.

### shm_wr_delay_comp_switch

**Description**

Shared memory relay flag. 0: relay mode; 1: non-relay mode.

**Recommendation**

This configuration does not affect performance.

## Configuration Items of dump

The `dump` section controls packet capture on the data plane. For details about the configuration items, see [**Table 6** dump configuration items](#dump-configuration-items).

**Table 6** dump configuration items<a id="dump-configuration-items"></a>

|Configuration Item|Type|Value Range|Default Value|Description|
|--|--|--|--|--|
|`dump_enable`|Integer|0 to 1|0|Data dump switch. The value can be 0 or 1.|
|`dump_path`|String|Non-empty directory path. When this feature is enabled, the directory must exist and be writable.|`/opt/hlc/dump`|PCAP file output directory|
|`dump_flush_interval_us`|Integer|1 to 4294967295|1000|Interval for the timer to check whether data needs to be dumped, in microseconds|
|`dump_max_file_bytes`|Integer|1048576 to 4294967295|1073741824|Maximum size of a single file, in bytes|
|`dump_cpu_cores`|Integer array|The value must not overlap with the cores bound to the main process.|`[]`|Binds the background file write thread to CPU cores.|

### dump_enable

**Description**

Data dump switch. The value can be 0 or 1.

**Recommendation**

This configuration affects the send and recv performance. Enable it only during fault location.

### dump_path

**Description**

PCAP file output directory, which must be a non-empty directory. When this feature is enabled, the directory must exist and be writable.

**Recommendation**

This configuration does not affect performance.

### dump_flush_interval_us and dump_max_file_bytes

**Description**

`dump_flush_interval_us` specifies the timer interval in microseconds for checking whether data needs to be dumped, with a valid range of 1 to 4294967295. `dump_max_file_bytes` specifies the maximum size of a single file in bytes, with a valid range of 1048576 to 4294967295.

**Recommendation**

This configuration does not affect performance.

### dump_cpu_cores

**Description**

Binds the background file write thread to CPU cores.

**Recommendation**

The value must not overlap with the cores bound to the main process. This configuration does not affect performance.

## Environment Variables

In addition to the configuration file, HLC supports selecting a specific configuration file via the `HLC_CONFIG_PATH` environment variable. Its value is a path including the file name, and an absolute path is recommended.

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|
