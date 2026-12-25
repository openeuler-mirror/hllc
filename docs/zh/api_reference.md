Copyright (c) 2026 Huawei Technologies Co., Ltd.

This work (HLC API参考) is licensed under the Creative Commons Attribution 4.0 International License (CC BY 4.0).
To view a copy of this license, visit https://creativecommons.org/licenses/by/4.0

# API参考

## 接口说明

HLC 以 `libhlc.so` 通过 `LD_PRELOAD` 注入业务进程，以同名强符号覆盖 C 标准库的 socket 系统调用，将 IPv4 TCP/UDP 通信由内核协议栈透明地切换到基于共享内存的中转，业务代码无需改动，也无需链接 HLC 库。

HLC 对外提供 38 个接口，接口原型与标准 socket 接口一致，仅在满足拦截条件时改变内部实现，否则透传内核。接口列表如[**表 1** HLC接口列表](#HLC接口列表)所示。

**表 1** HLC接口列表<a id="HLC接口列表"></a>

|序号|接口名称|接口说明|
|--|--|--|
|1|`socket`|创建套接字。|
|2|`bind`|绑定套接字到本地地址。|
|3|`connect`|发起 TCP 连接或设置 UDP 目的地址。|
|4|`listen`|设置套接字为侦听模式。|
|5|`accept`|接受 TCP 连接请求。|
|6|`getsockopt`|获取套接字选项。|
|7|`setsockopt`|设置套接字选项。|
|8|`recv`|接收数据（TCP/UDP）。|
|9|`recvfrom`|接收数据并按需返回对端地址（TCP/UDP）。|
|10|`send`|发送数据（TCP/UDP）。|
|11|`sendto`|向指定的 UDP 地址或已连接的 TCP 对端发送数据。|
|12|`close`|关闭套接字文件描述符。|
|13|`select`|多路复用 I/O 管理。|
|14|`epoll_create`|epoll 实例创建。|
|15|`epoll_ctl`|控制 epoll 监管的事件。|
|16|`epoll_wait`|等待 epoll 事件发生。|
|17|`shutdown`|关闭套接字的读、写或读写方向。|
|18|`getpeername`|获取对端地址。|
|19|`poll`|检查一组文件描述符的就绪状态。|
|20|`ppoll`|带纳秒精度和信号掩码的 poll。|
|21|`epoll_create1`|创建 epoll 实例并设置标志。|
|22|`epoll_pwait`|带信号掩码的 epoll 等待。|
|23|`read`|读取数据。|
|24|`write`|写入数据。|
|25|`fork`|创建子进程。|
|26|`dup`|复制文件描述符。|
|27|`dup2`|复制文件描述符到指定编号。|
|28|`dup3`|带标志的 dup2。|
|29|`writev`|分散写。|
|30|`readv`|分散读。|
|31|`sendmsg`|通过 socket 发送 msg 描述的数据。|
|32|`recvmsg`|从 socket 接收数据到多个缓冲区。|
|33|`sendmmsg`|一次调用按顺序发送多条消息。|
|34|`recvmmsg`|一次调用批量接收消息。|
|35|`getsockname`|获取 socket 当前的本地地址。|
|36|`fcntl`|对文件描述符执行控制操作。|
|37|`fcntl64`|`fcntl` 的 64 位版本。|
|38|`ioctl`|对文件描述符执行设备控制操作。|

**约束**

以下约束适用于 HLC 接管的套接字。

1. `max_fd_num` 表示 HLC 可管理的最大文件描述符编号，为初始化时 `RLIMIT_NOFILE` 的软限制减 1。
2. 单个收发缓冲区的长度或单条消息的缓冲区总长度不得超过 `UINT32_MAX` 字节。UDP 每条报文最多发送 65535 字节。

## socket

**接口定义**

```c
int socket(int domain, int type, int protocol);
```

**接口描述**

创建套接字。

**接口约束**

NA。

**参数说明**

如[**表 2** 参数说明](#socket参数说明)所示。

**表 2** 参数说明<a id="socket参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`domain`|I|`AF_INET`|int|协议族，目前支持 IPV4 `AF_INET`|1.0.0|
|`type`|I|`SOCK_STREAM`、`SOCK_DGRAM`|int|可叠加 `SOCK_NONBLOCK`、`SOCK_CLOEXEC` 标志|1.0.0|
|`protocol`|I|`IPPROTO_TCP`、`IPPROTO_UDP`、`IPPROTO_IP`、`0`|int|socket 协议|1.0.0|

**接口返回值**

如[**表 3** 接口返回值](#socket返回值)所示。

**表 3** 接口返回值<a id="socket返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|创建 socket 失败|
|`SOCKET_OK`|`n`|套接字描述符|

## bind

**接口定义**

```c
int bind(int fd, const struct sockaddr *sa, socklen_t sa_len);
```

**接口描述**

绑定套接字到本地地址。

**接口约束**

NA。

**参数说明**

如[**表 4** 参数说明](#bind参数说明)所示。

**表 4** 参数说明<a id="bind参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字描述符|1.0.0|
|`sa`|I|valid ptr|const struct sockaddr *|绑定至套接字的地址信息|1.0.0|
|`sa_len`|I|`>0`|socklen_t|地址信息结构体长度|1.0.0|

**接口返回值**

如[**表 5** 接口返回值](#bind返回值)所示。

**表 5** 接口返回值<a id="bind返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_OK`|`0`|成功|
|`SOCKET_ERR`|`-1`|失败|

## connect

**接口定义**

```c
int connect(int fd, const struct sockaddr *sa, socklen_t sa_len);
```

**接口描述**

TCP 主动建立连接。UDP 设置后续发送使用的目的地址。

**接口约束**

NA。

**参数说明**

如[**表 6** 参数说明](#connect参数说明)所示。

**表 6** 参数说明<a id="connect参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字描述符|1.0.0|
|`sa`|I|valid ptr|const struct sockaddr *|对端地址信息|1.0.0|
|`sa_len`|I|`>0`|socklen_t|地址信息结构体长度|1.0.0|

**接口返回值**

如[**表 7** 接口返回值](#connect返回值)所示。

**表 7** 接口返回值<a id="connect返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_OK`|`0`|成功|
|`SOCKET_ERR`|`-1`|非阻塞 TCP 连接中，`errno` 为 `EINPROGRESS` 表示正在连接，可通过 `getsockopt` 查询 `SO_ERROR` 获取连接结果。其他错误见 `errno`|

## listen

**接口定义**

```c
int listen(int fd, int backlog);
```

**接口描述**

设置套接字为侦听模式。

**接口约束**

NA。

**参数说明**

如[**表 8** 参数说明](#listen参数说明)所示。

**表 8** 参数说明<a id="listen参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|侦听的套接字|1.0.0|
|`backlog`|I|`0` ~ `SOMAXCONN`|int|保留参数，用于兼容标准 socket 接口|1.0.0|

**接口返回值**

如[**表 9** 接口返回值](#listen返回值)所示。

**表 9** 接口返回值<a id="listen返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_OK`|`0`|成功|
|`SOCKET_ERR`|`-1`|失败|

## accept

**接口定义**

```c
int accept(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**接口描述**

接受 TCP 连接请求。

**接口约束**

NA。

**参数说明**

如[**表 10** 参数说明](#accept参数说明)所示。

**表 10** 参数说明<a id="accept参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|本地正在侦听的套接字描述符|1.0.0|
|`sa`|O|NULL or valid ptr|struct sockaddr *|客户端地址信息|1.0.0|
|`p_sa_len`|I/O|NULL or valid ptr|socklen_t *|客户端地址信息结构体长度，`sa` 为空时可同时为空|1.0.0|

**接口返回值**

如[**表 11** 接口返回值](#accept返回值)所示。

**表 11** 接口返回值<a id="accept返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`RETURN_NUM`|`>=0`|建链成功的套接字描述符|
|`SOCKET_ERR`|`-1`|失败|

## getsockopt

**接口定义**

```c
int getsockopt(int fd, int level, int optname, void *optval, socklen_t *optlen);
```

**接口描述**

获取套接字选项。

**接口约束**

NA。

**参数说明**

如[**表 12** 参数说明](#getsockopt参数说明)所示。

**表 12** 参数说明<a id="getsockopt参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字描述符，获取该参数指定的套接字的选项|1.0.0|
|`level`|I|`SOL_SOCKET`、`IPPROTO_IP`|int|选项所在协议层|1.0.0|
|`optname`|I|`SO_REUSEADDR`、`SO_RCVTIMEO`、`SO_SNDTIMEO`、`SO_ERROR`（TCP）|int|需查询的选项名|1.0.0|
|`optval`|O|valid ptr|void *|指向获取到选项值的缓冲区的指针|1.0.0|
|`optlen`|I/O|valid ptr|socklen_t *|传入缓冲区容量，返回实际选项长度|1.0.0|

**接口返回值**

如[**表 13** 接口返回值](#getsockopt返回值)所示。

**表 13** 接口返回值<a id="getsockopt返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_OK`|`0`|成功|
|`SOCKET_ERR`|`-1`|失败|

## setsockopt

**接口定义**

```c
int setsockopt(int fd, int level, int optname, const void *optval, socklen_t optlen);
```

**接口描述**

设置套接字选项。

**接口约束**

NA。

**参数说明**

如[**表 14** 参数说明](#setsockopt参数说明)所示。

**表 14** 参数说明<a id="setsockopt参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字描述符，设置该参数指定的套接字的选项|1.0.0|
|`level`|I|`SOL_SOCKET`、`IPPROTO_IP`|int|选项所在协议层|1.0.0|
|`optname`|I|`IP_DROP_MEMBERSHIP`、`IP_ADD_MEMBERSHIP`、`SO_REUSEADDR`、`IP_MULTICAST_LOOP`、`SO_RCVTIMEO`、`SO_SNDTIMEO`|int|需设置的选项名|1.0.0|
|`optval`|I|valid ptr|const void *|指向选项值的缓冲区的指针|1.0.0|
|`optlen`|I|`>0`|socklen_t|选项值的缓冲区的长度|1.0.0|

**接口返回值**

如[**表 15** 接口返回值](#setsockopt返回值)所示。

**表 15** 接口返回值<a id="setsockopt返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_OK`|`0`|成功|
|`SOCKET_ERR`|`-1`|失败|

## recv

**接口定义**

```c
ssize_t recv(int fd, void *buf, size_t len, int flags);
```

**接口描述**

接收数据（TCP/UDP）。

**接口约束**

NA。

**参数说明**

如[**表 16** 参数说明](#recv参数说明)所示。

**表 16** 参数说明<a id="recv参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|接收报文的套接字描述符|1.0.0|
|`buf`|O|valid ptr|void *|指向承载报文 buffer 的指针|1.0.0|
|`len`|I|`>=0`|size_t|承载报文 buffer 的长度|1.0.0|
|`flags`|I|`>=0`|int|传递给函数的标记|1.0.0|

**接口返回值**

如[**表 17** 接口返回值](#recv返回值)所示。

**表 17** 接口返回值<a id="recv返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`RECVD_NUM`|`n`|消息字节长度|
|`RECVD_NUM`|`0`|接收缓冲区长度为 0，或 TCP 读方向已关闭|
|`SOCKET_ERR`|`-1`|非阻塞无数据或接收超时时，`errno` 为 `EAGAIN`|

## recvfrom

**接口定义**

```c
ssize_t recvfrom(int fd, void *buf, size_t len, int flags, struct sockaddr *sa, socklen_t *p_sa_len);
```

**接口描述**

接收数据，按需将发送方地址填入 `sa`。

**接口约束**

NA。

**参数说明**

如[**表 18** 参数说明](#recvfrom参数说明)所示。

**表 18** 参数说明<a id="recvfrom参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|接收报文的套接字描述符|1.0.0|
|`buf`|O|valid ptr|void *|指向承载报文 buffer 的指针|1.0.0|
|`len`|I|`>=0`|size_t|承载报文 buffer 的长度|1.0.0|
|`flags`|I|`>=0`|int|传递给函数的标记|1.0.0|
|`sa`|O|NULL or valid ptr|struct sockaddr *|对端地址信息|1.0.0|
|`p_sa_len`|I/O|NULL or valid ptr|socklen_t *|对端地址信息结构体长度，`sa` 为空时可同时为空|1.0.0|

**接口返回值**

如[**表 19** 接口返回值](#recvfrom返回值)所示。

**表 19** 接口返回值<a id="recvfrom返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`RECVD_NUM`|`>0`|返回接收到的字节数|
|`RECVD_NUM`|`0`|接收缓冲区长度为 0，或 TCP 读方向已关闭|
|`SOCKET_ERR`|`-1`|非阻塞无数据或接收超时时，`errno` 为 `EAGAIN`|

## send

**接口定义**

```c
ssize_t send(int fd, const void *msg, size_t len, int flags);
```

**接口描述**

发送数据（TCP/UDP）。

**接口约束**

TCP 套接字须已建立连接。UDP 套接字须先通过 `connect` 设置目的地址。

**参数说明**

如[**表 20** 参数说明](#send参数说明)所示。

**表 20** 参数说明<a id="send参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`msg`|I|valid ptr|const void *|待发送的消息|1.0.0|
|`len`|I|`>=0`|size_t|待发送消息的长度，单位字节|1.0.0|
|`flags`|I|`>=0`|int|标志位|1.0.0|

**接口返回值**

如[**表 21** 接口返回值](#send返回值)所示。

**表 21** 接口返回值<a id="send返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SENT_NUM`|`>=0`|返回发送的字节数，UDP 发送成功不保证对端收到报文|

## sendto

**接口定义**

```c
ssize_t sendto(int fd, const void *msg, size_t len, int flags,
               const struct sockaddr *to, socklen_t tolen);
```

**接口描述**

UDP 向指定的目的地址发送数据。TCP 向已连接的对端发送数据。

**接口约束**

UDP 可通过 `to` 指定目的地址，也可使用 `connect` 设置的目的地址。组播发送失败时，部分接收方可能已收到报文。

**参数说明**

如[**表 22** 参数说明](#sendto参数说明)所示。

**表 22** 参数说明<a id="sendto参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`msg`|I|valid ptr|const void *|待发送的消息|1.0.0|
|`len`|I|`>=0`|size_t|消息长度|1.0.0|
|`flags`|I|`>=0`|int|标志位|1.0.0|
|`to`|I|NULL or valid ptr|const struct sockaddr *|UDP 目的地址，已通过 `connect` 设置时可为 NULL|1.0.0|
|`tolen`|I|`>=0`|socklen_t|目的地址结构体长度，`to` 为 NULL 时填 0|1.0.0|

**接口返回值**

如[**表 23** 接口返回值](#sendto返回值)所示。

**表 23** 接口返回值<a id="sendto返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SENT_NUM`|`>=0`|返回发送的字节数，UDP 发送成功不保证对端收到报文|

## close

**接口定义**

```c
int close(int fd);
```

**接口描述**

关闭套接字文件描述符。

**接口约束**

NA。

**参数说明**

如[**表 24** 参数说明](#close参数说明)所示。

**表 24** 参数说明<a id="close参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|

**接口返回值**

如[**表 25** 接口返回值](#close返回值)所示。

**表 25** 接口返回值<a id="close返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SOCKET_OK`|`0`|成功|

## select

**接口定义**

```c
int select(int nfds, fd_set *rds, fd_set *wrs, fd_set *exs, struct timeval *timeout);
```

**接口描述**

多路复用 I/O 管理。

**接口约束**

NA。

**参数说明**

如[**表 26** 参数说明](#select参数说明)所示。

**表 26** 参数说明<a id="select参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`nfds`|I|`>=0`|int|所有文件描述符的最大值加 1|1.0.0|
|`rds`|I/O|NULL or valid ptr|fd_set *|用来检查一组可读性的文件描述符|1.0.0|
|`wrs`|I/O|NULL or valid ptr|fd_set *|用来检查一组可写性的文件描述符|1.0.0|
|`exs`|I/O|NULL or valid ptr|fd_set *|用来检查一组异常条件的文件描述符|1.0.0|
|`timeout`|I|NULL or valid ptr|struct timeval *|等待超时时间|1.0.0|

**接口返回值**

如[**表 27** 接口返回值](#select返回值)所示。

**表 27** 接口返回值<a id="select返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`<0`|select 错误|
|`SELECT_TIMEO`|`=0`|等待超时，没有可读写或错误的文件|
|`SELECT_NUM`|`>0`|表示某些文件可读或可写|

## epoll_create

**接口定义**

```c
int epoll_create(int size);
```

**接口描述**

epoll 实例创建。

**接口约束**

NA。

**参数说明**

如[**表 28** 参数说明](#epoll_create参数说明)所示。

**表 28** 参数说明<a id="epoll_create参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`size`|I|`>0`|int|epoll 实例分配的文件描述符数量（Linux 2.6.8 之后被忽略）|1.0.0|

**接口返回值**

如[**表 29** 接口返回值](#epoll_create返回值)所示。

**表 29** 接口返回值<a id="epoll_create返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`EPOLL_EVENT_NUM`|`>=0`|epfd文件描述符|

## epoll_ctl

**接口定义**

```c
int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event);
```

**接口描述**

控制 epoll 监管的事件。

**接口约束**

NA。

**参数说明**

如[**表 30** 参数说明](#epoll_ctl参数说明)所示。

**表 30** 参数说明<a id="epoll_ctl参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`epfd`|I|`>=0`|int|epoll 实例的文件描述符|1.0.0|
|`op`|I|`EPOLL_CTL_ADD`、`EPOLL_CTL_MOD`、`EPOLL_CTL_DEL`|int|要执行的操作|1.0.0|
|`fd`|I|`>=0`|int|要操作的目标文件描述符|1.0.0|
|`event`|I|valid ptr，`EPOLL_CTL_DEL` 时可为 NULL|struct epoll_event *|监听的事件|1.0.0|

**接口返回值**

如[**表 31** 接口返回值](#epoll_ctl返回值)所示。

**表 31** 接口返回值<a id="epoll_ctl返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SOCKET_OK`|`=0`|成功|

## epoll_wait

**接口定义**

```c
int epoll_wait(int epfd, struct epoll_event *events, int maxevents, int timeout);
```

**接口描述**

等待 epoll 事件发生。

**接口约束**

NA。

**参数说明**

如[**表 32** 参数说明](#epoll_wait参数说明)所示。

**表 32** 参数说明<a id="epoll_wait参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`epfd`|I|`>=0`|int|epoll 实例文件描述符|1.0.0|
|`events`|O|valid array|struct epoll_event *|存放就绪事件的数组|1.0.0|
|`maxevents`|I|`>0`|int|一次调用最多可以处理的事件个数|1.0.0|
|`timeout`|I|`>=0` 或 `-1`|int|等待超时时间，单位毫秒，`-1` 表示无限等待|1.0.0|

**接口返回值**

如[**表 33** 接口返回值](#epoll_wait返回值)所示。

**表 33** 接口返回值<a id="epoll_wait返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`EPOLL_TIMEO`|`=0`|超时|
|`EPOLL_EVENT_NUM`|`>0`|返回准备就绪的文件描述符的数量|

## shutdown

**接口定义**

```c
int shutdown(int fd, int how);
```

**接口描述**

关闭 TCP 连接的读、写或读写方向。

**接口约束**

`fd` 必须是一个有效的套接字文件描述符。

**参数说明**

如[**表 34** 参数说明](#shutdown参数说明)所示。

**表 34** 参数说明<a id="shutdown参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`how`|I|`SHUT_RD`、`SHUT_WR`、`SHUT_RDWR`|int|关闭方向|1.0.0|

**接口返回值**

如[**表 35** 接口返回值](#shutdown返回值)所示。

**表 35** 接口返回值<a id="shutdown返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`HLC_OK`|`=0`|成功|

## getpeername

**接口定义**

```c
int getpeername(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**接口描述**

获取对端地址。

**接口约束**

`fd` 必须为有效且已连接的套接字。

**参数说明**

如[**表 36** 参数说明](#getpeername参数说明)所示。

**表 36** 参数说明<a id="getpeername参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|对端地址信息|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|对端地址信息结构体长度|1.0.0|

**接口返回值**

如[**表 37** 接口返回值](#getpeername返回值)所示。

**表 37** 接口返回值<a id="getpeername返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`HLC_OK`|`=0`|成功|

## poll

**接口定义**

```c
int poll(struct pollfd *fds, nfds_t nfds, int timeout);
```

**接口描述**

检查一组文件描述符，返回其中已就绪（可读、可写或异常）的描述符数量。

**接口约束**

NA。

**参数说明**

如[**表 38** 参数说明](#poll参数说明)所示。

**表 38** 参数说明<a id="poll参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fds`|I/O|valid array|struct pollfd *|文件描述符及关注事件；返回时填充实际发生的事件 `revents`|1.0.0|
|`nfds`|I|`>=0`|nfds_t|`fds` 数组的元素个数|1.0.0|
|`timeout`|I|`>=0` 或 `-1`|int|等待超时时间，单位毫秒，`-1` 表示无限等待|1.0.0|

**接口返回值**

如[**表 39** 接口返回值](#poll返回值)所示。

**表 39** 接口返回值<a id="poll返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|-|`0`|超时|
|`READY_FD_NUM`|`>0`|成功：就绪描述符个数|

## ppoll

**接口定义**

```c
int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *tmo_p,
          const sigset_t *sigmask);
```

**接口描述**

与 `poll()` 类似，但使用 `timespec` 提供纳秒级精度，并可在等待期间临时替换信号掩码。

**接口约束**

NA。

**参数说明**

如[**表 40** 参数说明](#ppoll参数说明)所示。

**表 40** 参数说明<a id="ppoll参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fds`|I/O|valid array|struct pollfd *|文件描述符及关注事件；返回时填充实际发生的事件 `revents`|1.0.0|
|`nfds`|I|`>=0`|nfds_t|`fds` 数组的元素个数|1.0.0|
|`tmo_p`|I|NULL or valid ptr|const struct timespec *|等待超时时间，NULL 表示无限等待|1.0.0|
|`sigmask`|I|NULL or valid ptr|const sigset_t *|等待期间临时替换的信号掩码|1.0.0|

**接口返回值**

如[**表 41** 接口返回值](#ppoll返回值)所示。

**表 41** 接口返回值<a id="ppoll返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|-|`0`|超时|
|`READY_FD_NUM`|`>0`|成功：就绪描述符个数|

## epoll_create1

**接口定义**

```c
int epoll_create1(int flags);
```

**接口描述**

创建 epoll 实例并设置标志。

**接口约束**

如需在执行 `exec` 时自动关闭该描述符，请设置 `EPOLL_CLOEXEC`。

**参数说明**

如[**表 42** 参数说明](#epoll_create1参数说明)所示。

**表 42** 参数说明<a id="epoll_create1参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`flags`|I|`0`、`EPOLL_CLOEXEC`|int|epoll 实例的标志|1.0.0|

**接口返回值**

如[**表 43** 接口返回值](#epoll_create1返回值)所示。

**表 43** 接口返回值<a id="epoll_create1返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`VALID_FD`|`>=0`|成功，返回非负文件描述符|

## epoll_pwait

**接口定义**

```c
int epoll_pwait(int epfd, struct epoll_event *events, int maxevents,
                int timeout, const sigset_t *sigmask);
```

**接口描述**

带信号掩码的 epoll 等待。

**接口约束**

`epfd` 必须为有效 epoll 描述符。

**参数说明**

如[**表 44** 参数说明](#epoll_pwait参数说明)所示。

**表 44** 参数说明<a id="epoll_pwait参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`epfd`|I|`>=0`|int|epoll 实例文件描述符|1.0.0|
|`events`|O|valid array|struct epoll_event *|存放就绪事件的数组|1.0.0|
|`maxevents`|I|`>0`|int|一次调用最多可以处理的事件个数|1.0.0|
|`timeout`|I|`>=0` 或 `-1`|int|等待超时时间，单位毫秒，`-1` 表示无限等待|1.0.0|
|`sigmask`|I|NULL or valid ptr|const sigset_t *|等待期间临时替换的信号掩码|1.0.0|

**接口返回值**

如[**表 45** 接口返回值](#epoll_pwait返回值)所示。

**表 45** 接口返回值<a id="epoll_pwait返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`READY_EVENT_NUM`|`>=0`|成功，返回就绪事件的数量|

## read

**接口定义**

```c
ssize_t read(int fd, void *buf, size_t count);
```

**接口描述**

读取数据。

**接口约束**

`fd` 必须为打开且可读的文件描述符（不能为目录）。

**参数说明**

如[**表 46** 参数说明](#read参数说明)所示。

**表 46** 参数说明<a id="read参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|文件描述符|1.0.0|
|`buf`|O|valid ptr|void *|指向承载数据的 buffer|1.0.0|
|`count`|I|`>=0`|size_t|期望读取的长度，单位字节|1.0.0|

**接口返回值**

如[**表 47** 接口返回值](#read返回值)所示。

**表 47** 接口返回值<a id="read返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`READ_SIZE`|`>=0`|成功：实际读取到的字节数。`count` 为 0 时也返回 0|

## write

**接口定义**

```c
ssize_t write(int fd, const void *buf, size_t count);
```

**接口描述**

写入数据。

**接口约束**

`fd` 必须为打开且可写的文件描述符。

**参数说明**

如[**表 48** 参数说明](#write参数说明)所示。

**表 48** 参数说明<a id="write参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|文件描述符|1.0.0|
|`buf`|I|valid ptr|const void *|指向待写入的数据|1.0.0|
|`count`|I|`>=0`|size_t|待写入的长度，单位字节|1.0.0|

**接口返回值**

如[**表 49** 接口返回值](#write返回值)所示。

**表 49** 接口返回值<a id="write返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`WRITE_SIZE`|`>=0`|成功：实际写入的字节数|

## fork

**接口定义**

```c
pid_t fork(void);
```

**接口描述**

创建一个与调用进程几乎完全相同的子进程（复制地址空间、文件描述符表、信号处理等），父进程返回子进程 PID、子进程返回 0、失败返回 -1。

**接口约束**

子进程继承 TCP 连接或监听套接字后，父子进程应分别关闭各自不再使用的文件描述符。

**参数说明**

无。

**接口返回值**

如[**表 50** 接口返回值](#fork返回值)所示。

**表 50** 接口返回值<a id="fork返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|-|`>=0`|成功：父进程返回子进程 PID、子进程返回 0|

## dup

**接口定义**

```c
int dup(int oldfd);
```

**接口描述**

复制文件描述符 `oldfd`，返回当前进程中编号最小的空闲文件描述符。

**接口约束**

`oldfd` 必须是有效且已打开的文件描述符。

**参数说明**

如[**表 51** 参数说明](#dup参数说明)所示。

**表 51** 参数说明<a id="dup参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`oldfd`|I|`0` ~ `max_fd_num`|int|待复制的文件描述符|1.0.0|

**接口返回值**

如[**表 52** 接口返回值](#dup返回值)所示。

**表 52** 接口返回值<a id="dup返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`fd`|`>=0`|成功：新分配的文件描述符|

## dup2

**接口定义**

```c
int dup2(int oldfd, int newfd);
```

**接口描述**

复制文件描述符 `oldfd` 到 `newfd`，必要时先关闭 `newfd`。

**接口约束**

`oldfd` 必须是有效且已打开的文件描述符；若无效，调用失败且不会关闭 `newfd`。

**参数说明**

如[**表 53** 参数说明](#dup2参数说明)所示。

**表 53** 参数说明<a id="dup2参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`oldfd`|I|`0` ~ `max_fd_num`|int|待复制的文件描述符|1.0.0|
|`newfd`|I|`0` ~ `max_fd_num`|int|目标文件描述符|1.0.0|

**接口返回值**

如[**表 54** 接口返回值](#dup2返回值)所示。

**表 54** 接口返回值<a id="dup2返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`fd`|`>=0`|成功：返回指定的目标文件描述符|

## dup3

**接口定义**

```c
int dup3(int oldfd, int newfd, int flags);
```

**接口描述**

带标志的 `dup2`。

**接口约束**

`oldfd` 必须是有效且已打开的文件描述符。

**参数说明**

如[**表 55** 参数说明](#dup3参数说明)所示。

**表 55** 参数说明<a id="dup3参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`oldfd`|I|`0` ~ `max_fd_num`|int|待复制的文件描述符|1.0.0|
|`newfd`|I|`0` ~ `max_fd_num`|int|目标文件描述符|1.0.0|
|`flags`|I|`0`、`O_CLOEXEC`|int|标志位|1.0.0|

**接口返回值**

如[**表 56** 接口返回值](#dup3返回值)所示。

**表 56** 接口返回值<a id="dup3返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`fd`|`>=0`|成功：返回指定的目标文件描述符|

## writev

**接口定义**

```c
ssize_t writev(int fd, const struct iovec *iov, int iovcnt);
```

**接口描述**

分散写，将多个缓冲区的内容依次写入。

**接口约束**

`fd` 必须是已连接的 TCP 套接字。

**参数说明**

如[**表 57** 参数说明](#writev参数说明)所示。

**表 57** 参数说明<a id="writev参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|文件描述符|1.0.0|
|`iov`|I|valid array|const struct iovec *|待写入的缓冲区数组|1.0.0|
|`iovcnt`|I|1 ~ 1024|int|缓冲区数组的元素个数|1.0.0|

**接口返回值**

如[**表 58** 接口返回值](#writev返回值)所示。

**表 58** 接口返回值<a id="writev返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`WRITE_SIZE`|`>=0`|成功：实际写入的字节数|

## readv

**接口定义**

```c
ssize_t readv(int fd, const struct iovec *iov, int iovcnt);
```

**接口描述**

分散读，将数据依次读入多个缓冲区。

**接口约束**

`fd` 必须是已连接的 TCP 套接字。

**参数说明**

如[**表 59** 参数说明](#readv参数说明)所示。

**表 59** 参数说明<a id="readv参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|文件描述符|1.0.0|
|`iov`|O|valid array|const struct iovec *|承载数据的缓冲区数组|1.0.0|
|`iovcnt`|I|1 ~ 1024|int|缓冲区数组的元素个数|1.0.0|

**接口返回值**

如[**表 60** 接口返回值](#readv返回值)所示。

**表 60** 接口返回值<a id="readv返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_ERR`|`-1`|失败，并设置 errno|
|`READ_SIZE`|`>=0`|成功：实际读取到的字节数（包含0表示EOF）|

## sendmsg

**接口定义**

```c
ssize_t sendmsg(int fd, const struct msghdr *message, int flags);
```

**接口描述**

发送 `msg_iov` 指定的一个或多个缓冲区中的数据。

**接口约束**

`msg_iovlen` 必须小于 1024，不支持发送辅助数据。

**参数说明**

如[**表 61** 参数说明](#sendmsg参数说明)所示。

**表 61** 参数说明<a id="sendmsg参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`message`|I|valid ptr|const struct msghdr *|待发送的消息描述|1.0.0|
|`flags`|I|`>=0`|int|标志位|1.0.0|

**接口返回值**

如[**表 62** 接口返回值](#sendmsg返回值)所示。

**表 62** 接口返回值<a id="sendmsg返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SENT_NUM`|`>=0`|成功，返回发送的字节数|

## recvmsg

**接口定义**

```c
ssize_t recvmsg(int fd, struct msghdr *message, int flags);
```

**接口描述**

将接收的数据写入 `msg_iov` 指定的缓冲区。UDP 可通过 `msg_name` 返回源地址。

**接口约束**

`msg_iovlen` 必须小于 1024，不返回辅助数据和消息标志。

**参数说明**

如[**表 63** 参数说明](#recvmsg参数说明)所示。

**表 63** 参数说明<a id="recvmsg参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`message`|I/O|valid ptr|struct msghdr *|接收消息描述|1.0.0|
|`flags`|I|`>=0`|int|标志位|1.0.0|

**接口返回值**

如[**表 64** 接口返回值](#recvmsg返回值)所示。

**表 64** 接口返回值<a id="recvmsg返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`RECVD_NUM`|`n`|消息字节长度|
|`SOCKET_EOF`|`0`|TCP 读方向已关闭|
|`SOCKET_ERR`|`-1`|失败|

## sendmmsg

**接口定义**

```c
int sendmmsg(int fd, struct mmsghdr *msgvec, unsigned int vlen, int flags);
```

**接口描述**

通过一次调用，按顺序发送 `msgvec` 描述的多条消息。

**接口约束**

仅支持 UDP。可为每条消息指定目的地址，也可使用 `connect` 设置的目的地址。

**参数说明**

如[**表 65** 参数说明](#sendmmsg参数说明)所示。

**表 65** 参数说明<a id="sendmmsg参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`msgvec`|I/O|valid array|struct mmsghdr *|待发送的消息数组，返回各项 `msg_len`|1.0.0|
|`vlen`|I|1 ~ 1024|unsigned int|消息数组的元素个数|1.0.0|
|`flags`|I|`>=0`|int|标志位|1.0.0|

**接口返回值**

如[**表 66** 接口返回值](#sendmmsg返回值)所示。

**表 66** 接口返回值<a id="sendmmsg返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`SOCKET_ERR`|`-1`|失败|
|`SENT_NUM`|`>0`|发送成功的消息数。部分成功时，成功的条目可能不连续|

## recvmmsg

**接口定义**

```c
int recvmmsg(int sockfd, struct mmsghdr *msgvec, unsigned int vlen, int flags,
             struct timespec *timeout);
```

**接口描述**

通过一次调用，从 socket 批量接收消息。返回值表示接收结果条目数，每项数据长度记录在对应的 `msg_len` 中，支持指定相对超时时间。

**接口约束**

仅支持 UDP。阻塞接收时，实际等待时间可能超过 `timeout` 指定的时长。

**参数说明**

如[**表 67** 参数说明](#recvmmsg参数说明)所示。

**表 67** 参数说明<a id="recvmmsg参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`sockfd`|I|`>=0`|int|接收报文的套接字描述符|1.0.0|
|`msgvec`|I/O|有效内存地址|struct mmsghdr *|输入接收缓冲区信息，输出各项 `msg_len` 及 `msg_hdr` 中的接收结果|1.0.0|
|`vlen`|I|1 ~ 1024|unsigned int|最多接收的结果条目数|1.0.0|
|`flags`|I|`>=0`|int|传递给函数的标记|1.0.0|
|`timeout`|I|NULL 或有效相对时间|struct timespec *|批量接收的等待时长，NULL 表示不设置批量超时|1.0.0|

**接口返回值**

如[**表 68** 接口返回值](#recvmmsg返回值)所示。

**表 68** 接口返回值<a id="recvmmsg返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`RECVD_NUM`|`>0`|实际接收的条目数，可能小于 `vlen`|
|`SOCKET_ERR`|`-1`|未收到任何条目或参数错误|

## getsockname

**接口定义**

```c
int getsockname(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**接口描述**

获取 socket 当前的本地地址，将地址信息写入 `sa` 指向的缓冲区，并通过 `p_sa_len` 返回实际长度。

**接口约束**

`fd` 必须是有效的 socket 文件描述符。

**参数说明**

如[**表 69** 参数说明](#getsockname参数说明)所示。

**表 69** 参数说明<a id="getsockname参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`0` ~ `max_fd_num`|int|套接字文件描述符|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|本地地址信息|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|地址信息结构体长度|1.0.0|

**接口返回值**

如[**表 70** 接口返回值](#getsockname返回值)所示。

**表 70** 接口返回值<a id="getsockname返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_OK`|`0`|成功|
|`HLC_ERR`|`-1`|失败|

## fcntl

**接口定义**

```c
int fcntl(int fd, int cmd, ...);
```

**接口描述**

对文件描述符 `fd` 执行 `cmd` 指定的控制操作，包括复制文件描述符、获取或设置描述符标志、获取或设置文件状态标志，以及文件锁操作等。

**接口约束**

NA。

**参数说明**

如[**表 71** 参数说明](#fcntl参数说明)所示。

**表 71** 参数说明<a id="fcntl参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|待操作的文件描述符|1.0.0|
|`cmd`|I|见 `fcntl` 命令取值|int|要执行的控制命令|1.0.0|
|`...`|I/O|依 `cmd` 而定|可变|命令参数|1.0.0|

**接口返回值**

如[**表 72** 接口返回值](#fcntl返回值)所示。

**表 72** 接口返回值<a id="fcntl返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_OK`|`>=0`|成功|
|`HLC_ERR`|`-1`|失败|

## fcntl64

**接口定义**

```c
int fcntl64(int fd, int cmd, ...);
```

**接口描述**

对文件描述符 `fd` 执行 `cmd` 指定的控制操作，包括复制文件描述符、获取或设置描述符标志、获取或设置文件状态标志，以及文件锁操作等。为 `fcntl` 的 64 位版本。

**接口约束**

NA。

**参数说明**

如[**表 73** 参数说明](#fcntl64参数说明)所示。

**表 73** 参数说明<a id="fcntl64参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|待操作的文件描述符|1.0.0|
|`cmd`|I|见 `fcntl` 命令取值|int|要执行的控制命令|1.0.0|
|`...`|I/O|依 `cmd` 而定|可变|命令参数|1.0.0|

**接口返回值**

如[**表 74** 接口返回值](#fcntl64返回值)所示。

**表 74** 接口返回值<a id="fcntl64返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_OK`|`>=0`|成功|
|`HLC_ERR`|`-1`|失败|

## ioctl

**接口定义**

```c
int ioctl(int fd, unsigned long int op, ...);
```

**接口描述**

对文件描述符 `fd` 所引用的设备、socket 或其他支持控制操作的对象，执行指定的操作。

**接口约束**

`fd` 必须是有效且已打开的文件描述符。

**参数说明**

如[**表 75** 参数说明](#ioctl参数说明)所示。

**表 75** 参数说明<a id="ioctl参数说明"></a>

|输入参数|输入/输出|范围|数据类型|含义|版本|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|待操作的文件描述符|1.0.0|
|`op`|I|见具体命令定义|unsigned long int|要执行的控制命令|1.0.0|
|`...`|I/O|依 `op` 而定|可变|命令参数|1.0.0|

**接口返回值**

如[**表 76** 接口返回值](#ioctl返回值)所示。

**表 76** 接口返回值<a id="ioctl返回值"></a>

|返回码|返回值|描述|
|--|--|--|
|`HLC_OK`|`>=0`|成功|
|`HLC_ERR`|`-1`|失败|

## 缩略语

| 缩略语 | 英文全名 | 中文解释 |
| --- | --- | --- |
| HLC | Hyper-Lowlatency-Communication | 面向证券核心交易系统的极速内存中间件 |
| IPC | Inter-Process Communication | 进程间通信 |
| UB | Unified Bus | 灵衢总线 |
| UBSE | UB_Service_Engine | 灵衢服务引擎 |
| UBSM | UB_Service_Memory | 灵衢服务内存 |
| SHM | Shared Memory | 共享内存 |
| RTT | Round-Trip Time | 往返时间，数据从发送端发出经接收端处理并返回至发送端收到确认的时间 |

## 修订记录

| 发布日期 | 修订记录 |
| --- | --- |
| 2026-12-30 | 第一次正式发布。 |
