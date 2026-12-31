# API Reference

This document provides the HLC API reference, including the overall API description and definition, description, restrictions, parameters, and return values of each interface. It is intended for users who need to call HLC interfaces.

## API Description

HLC injects service processes through `LD_PRELOAD` as a `libhlc.so` and overrides C standard library socket system calls with strong symbols of the same name to transparently switch IPv4 TCP/UDP traffic from the kernel protocol stack to shared-memory relaying. The service code does not need to be modified, and the HLC library does not need to be linked.

HLC provides 38 interfaces externally. The interface prototypes are the same as those of standard socket interfaces. It changes internal execution only when interception conditions are met; otherwise, passes through to the kernel. [**Table 1** HLC interface list](#hlc-interface-list) describes the HLC interfaces.

**Table 1** HLC interface list<a id="hlc-interface-list"></a>

|No.|Interface Name|Description|
|--|--|--|
|1|`socket`|Creates a socket.|
|2|`bind`|Binds a socket to a local address.|
|3|`connect`|Actively connects to the TCP/UDP server.|
|4|`listen`|Sets a socket to the listening mode.|
|5|`accept`|Accepts a TCP connection request.|
|6|`getsockopt`|Obtains socket options.|
|7|`setsockopt`|Sets socket options.|
|8|`recv`|Receives data (TCP/UDP).|
|9|`recvfrom`|Receives data and returns the peer address (UDP).|
|10|`send`|Sends data (TCP/UDP).|
|11|`sendto`|Sends UDP data to a specified address.|
|12|`close`|Closes a socket file descriptor.|
|13|`select`|Provides I/O multiplexing management.|
|14|`epoll_create`|Creates an epoll instance.|
|15|`epoll_ctl`|Controls epoll events.|
|16|`epoll_wait`|Waits for I/O events on an epoll instance.|
|17|`shutdown`|Closes the read, write, or read/write direction of a socket.|
|18|`getpeername`|Obtains the peer address.|
|19|`poll`|Checks the ready status of a group of file descriptors.|
|20|`ppoll`|`poll` with nanosecond precision and signal mask.|
|21|`epoll_create1`|Creates an epoll instance and sets flags.|
|22|`epoll_pwait`|`epoll_wait` with signal mask.|
|23|`read`|Reads data.|
|24|`write`|Writes data.|
|25|`fork`|Creates a child process.|
|26|`dup`|Duplicates a file descriptor.|
|27|`dup2`|Duplicates a file descriptor to a specified descriptor.|
|28|`dup3`|`dup2` with flags.|
|29|`writev`|Scatters writes.|
|30|`readv`|Scatters reads.|
|31|`sendmsg`|Sends data described by `msg` over a socket.|
|32|`recvmsg`|Receives data from a socket to multiple buffers.|
|33|`sendmmsg`|Sends multiple messages in order in a single call.|
|34|`recvmmsg`|Receives messages in batches in a single call.|
|35|`getsockname`|Obtains the current local address of a socket.|
|36|`fcntl`|Performs control operations on a file descriptor.|
|37|`fcntl64`|64-bit version of `fcntl`.|
|38|`ioctl`|Performs device control operations on a file descriptor.|

## socket

**Definition**

```c
int socket(int domain, int type, int protocol);
```

**Description**

Creates a socket.

**Constraints**

N/A

**Parameters**

See [**Table 2** Parameters](#socket-parameters).

**Table 2** Parameters<a id="socket-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`domain`|I|`AF_INET`|int|Protocol family. Currently, only IPv4 `AF_INET` is supported.|1.0.0|
|`type`|I|`SOCK_STREAM`, `SOCK_DGRAM`|int|Communication semantics. `SOCK_STREAM` and `SOCK_DGRAM` are supported.|1.0.0|
|`protocol`|I|`IPPROTO_TCP`, `IPPROTO_UDP`, `IPPROTO_IP`, `0`|int|Socket protocol|1.0.0|

**Returns**

See [**Table 3** Returns](#socket-returns).

**Table 3** Returns<a id="socket-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failed to create a socket.|
|`SOCKET_OK`|`n`|Socket descriptor|

## bind

**Definition**

```c
int bind(int fd, const struct sockaddr *sa, socklen_t sa_len);
```

**Description**

Binds a socket to a local address.

**Constraints**

N/A

**Parameters**

See [**Table 4** Parameters](#bind-parameters).

**Table 4** Parameters<a id="bind-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor|1.0.0|
|`sa`|I|valid ptr|const struct sockaddr *|Address information bound to the socket|1.0.0|
|`sa_len`|I|`>0`|socklen_t|Length of the address information structure|1.0.0|

**Returns**

See [**Table 5** Returns](#bind-returns).

**Table 5** Returns<a id="bind-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_OK`|`0`|Success|
|`SOCKET_ERR`|`-1`|Failure|

## connect

**Definition**

```c
int connect(int fd, const struct sockaddr *sa, socklen_t sa_len);
```

**Description**

Actively connects to the TCP/UDP server.

**Constraints**

N/A

**Parameters**

See [**Table 6** Parameters](#connect-parameters).

**Table 6** Parameters<a id="connect-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to maximum number of file descriptors in the system|int|Socket descriptor|1.0.0|
|`sa`|I|valid ptr|const struct sockaddr *|Server address information|1.0.0|
|`sa_len`|I|`>0`|socklen_t|Length of the address information structure|1.0.0|

**Returns**

See [**Table 7** Returns](#connect-returns).

**Table 7** Returns<a id="connect-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_OK`|`0`|Success|
|`SOCKET_ERR`|`-1`|Failure|

## listen

**Definition**

```c
int listen(int fd, int backlog);
```

**Description**

Sets a socket to the listening mode.

**Constraints**

N/A

**Parameters**

See [**Table 8** Parameters](#listen-parameters).

**Table 8** Parameters<a id="listen-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Listening socket|1.0.0|
|`backlog`|I|`0` to `SOMAXCONN`|int|Maximum number of connections waiting to be established|1.0.0|

**Returns**

See [**Table 9** Returns](#listen-returns).

**Table 9** Returns<a id="listen-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_OK`|`0`|Success|
|`SOCKET_ERR`|`-1`|Failure|

## accept

**Definition**

```c
int accept(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**Description**

Accepts a TCP connection request.

**Constraints**

N/A

**Parameters**

See [**Table 10** Parameters](#accept-parameters).

**Table 10** Parameters<a id="accept-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor used for local listening|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|Client address information|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|Length of the client address information structure|1.0.0|

**Returns**

See [**Table 11** Returns](#accept-returns).

**Table 11** Returns<a id="accept-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`RETURN_NUM`|`>=0`|Socket descriptor of the successfully created connection|
|`SOCKET_ERR`|`-1`|Failure|

## getsockopt

**Definition**

```c
int getsockopt(int fd, int level, int optname, void *optval, socklen_t *optlen);
```

**Description**

Obtains socket options.

**Constraints**

N/A

**Parameters**

See [**Table 12** Parameters](#getsockopt-parameters).

**Table 12** Parameters<a id="getsockopt-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor for option retrieval|1.0.0|
|`level`|I|`SOL_SOCKET`, `IPPROTO_IP`|int|Protocol layer where the option is located|1.0.0|
|`optname`|I|`IP_DROP_MEMBERSHIP`, `IP_ADD_MEMBERSHIP`, `SO_REUSEADDR`|int|Name of the option to be obtained|1.0.0|
|`optval`|O|valid ptr|void *|Pointer to the buffer holding the retrieved option value|1.0.0|
|`optlen`|O|`>0`|int|Length of the option value buffer|1.0.0|

**Returns**

See [**Table 13** Returns](#getsockopt-returns).

**Table 13** Returns<a id="getsockopt-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_OK`|`0`|Success|
|`SOCKET_ERR`|`-1`|Failure|

## setsockopt

**Definition**

```c
int setsockopt(int fd, int level, int optname, const void *optval, socklen_t optlen);
```

**Description**

Sets socket options.

**Constraints**

N/A

**Parameters**

See [**Table 14** Parameters](#setsockopt-parameters).

**Table 14** Parameters<a id="setsockopt-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor for option setting|1.0.0|
|`level`|I|`SOL_SOCKET`, `IPPROTO_IP`|int|Protocol layer where the option is located|1.0.0|
|`optname`|I|`IP_DROP_MEMBERSHIP`, `IP_ADD_MEMBERSHIP`, `SO_REUSEADDR`|int|Name of the option to be set|1.0.0|
|`optval`|I|valid ptr|const void *|Pointer to the buffer holding the option value|1.0.0|
|`optlen`|I|`>0`|socklen_t|Length of the option value buffer|1.0.0|

**Returns**

See [**Table 15** Returns](#setsockopt-returns).

**Table 15** Returns<a id="setsockopt-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_OK`|`0`|Success|
|`SOCKET_ERR`|`-1`|Failure|

## recv

**Definition**

```c
ssize_t recv(int fd, void *buf, size_t len, int flags);
```

**Description**

Receives data (TCP/UDP).

**Constraints**

N/A

**Parameters**

See [**Table 16** Parameters](#recv-parameters).

**Table 16** Parameters<a id="recv-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor for receiving data|1.0.0|
|`buf`|O|valid ptr|void *|Pointer to the buffer for received data|1.0.0|
|`len`|I|`>=0`|size_t|Length of the buffer for received data|1.0.0|
|`flags`|I|`>=0`|int|Flags passed to the function|1.0.0|

**Returns**

See [**Table 17** Returns](#recv-returns).

**Table 17** Returns<a id="recv-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`RECVD_NUM`|`n`|Message length (bytes)|
|`SOCKET_EOF`|`0`|End of a message|
|`SOCKET_ERR`|`-1`|Failure|

## recvfrom

**Definition**

```c
ssize_t recvfrom(int fd, void *buf, size_t len, int flags, struct sockaddr *sa, socklen_t *p_sa_len);
```

**Description**

Receives data and fills the source address in `sa` (UDP).

**Constraints**

N/A

**Parameters**

See [**Table 18** Parameters](#recvfrom-parameters).

**Table 18** Parameters<a id="recvfrom-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket descriptor for receiving data|1.0.0|
|`buf`|O|valid ptr|void *|Pointer to the buffer for received data|1.0.0|
|`len`|I|`>=0`|size_t|Length of the buffer for received data|1.0.0|
|`flags`|I|`>=0`|int|Flags passed to the function|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|Peer address information|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|Length of the peer address information structure|1.0.0|

**Returns**

See [**Table 19** Returns](#recvfrom-returns).

**Table 19** Returns<a id="recvfrom-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`RECVD_NUM`|`>0`|Number of received bytes|
|`SOCKET_EOF`|`=0`|No readable data available or socket closed|
|`SOCKET_ERR`|`-1`|Error|

## send

**Definition**

```c
ssize_t send(int fd, const void *msg, size_t len, int flags);
```

**Description**

Sends data (TCP/UDP).

**Constraints**

The TCP/UDP connection is successful.

**Parameters**

See [**Table 20** Parameters](#send-parameters).

**Table 20** Parameters<a id="send-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`msg`|I|valid ptr|const void *|Message to be sent|1.0.0|
|`len`|I|`>=0`|size_t|Message length, in bytes|1.0.0|
|`flags`|I|`>=0`|int|Flag bit|1.0.0|

**Returns**

See [**Table 21** Returns](#send-returns).

**Table 21** Returns<a id="send-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SENT_NUM`|`>=0`|Success. The number of sent bytes is returned.|

## sendto

**Definition**

```c
ssize_t sendto(int fd, const void *msg, size_t len, int flags,
               const struct sockaddr *to, socklen_t tolen);
```

**Description**

Sends UDP data to a specified address.

**Constraints**

N/A

**Parameters**

See [**Table 22** Parameters](#sendto-parameters).

**Table 22** Parameters<a id="sendto-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`msg`|I|valid ptr|const void *|Message to be sent|1.0.0|
|`len`|I|`>=0`|size_t|Message length|1.0.0|
|`flags`|I|`>=0`|int|Flag bit|1.0.0|
|`to`|I|valid ptr|const struct sockaddr *|Pointer to the destination socket address|1.0.0|
|`tolen`|I|`>0`|socklen_t|Length of `sockaddr`|1.0.0|

**Returns**

See [**Table 23** Returns](#sendto-returns).

**Table 23** Returns<a id="sendto-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SENT_NUM`|`>=0`|Success. The number of sent bytes is returned.|

## close

**Definition**

```c
int close(int fd);
```

**Description**

Closes a socket file descriptor.

**Constraints**

N/A

**Parameters**

See [**Table 24** Parameters](#close-parameters).

**Table 24** Parameters<a id="close-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|

**Returns**

See [**Table 25** Returns](#close-returns).

**Table 25** Returns<a id="close-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SOCKET_OK`|`0`|Success|

## select

**Definition**

```c
int select(int nfds, fd_set *rds, fd_set *wrs, fd_set *exs, struct timeval *timeout);
```

**Description**

Provides I/O multiplexing management.

**Constraints**

N/A

**Parameters**

See [**Table 26** Parameters](#select-parameters).

**Table 26** Parameters<a id="select-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`nfds`|I|`>0`|int|Maximum number of all file descriptors plus 1|1.0.0|
|`rds`|I|NULL or valid ptr|fd_set *|Set of file descriptors to check for readability|1.0.0|
|`wrs`|I|NULL or valid ptr|fd_set *|Set of file descriptors to check for writability|1.0.0|
|`exs`|I|NULL or valid ptr|fd_set *|Set of file descriptors to check for exceptions|1.0.0|
|`timeout`|I|NULL or valid ptr|struct timeval *|Wait timeout interval|1.0.0|

**Returns**

See [**Table 27** Returns](#select-returns).

**Table 27** Returns<a id="select-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`<0`|Select error|
|`SELECT_TIMEO`|`=0`|Operation timed out. No file is readable or writable, or an error occurs.|
|`SELECT_NUM`|`>0`|Some files are readable or writable.|

## epoll_create

**Definition**

```c
int epoll_create(int size);
```

**Description**

Creates an epoll instance.

**Constraints**

N/A

**Parameters**

See [**Table 28** Parameters](#epoll_create-parameters).

**Table 28** Parameters<a id="epoll_create-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`size`|I|`>0`|int|Number of file descriptors allocated to the epoll instance (ignored in Linux 2.6.8 and later)|1.0.0|

**Returns**

See [**Table 29** Returns](#epoll_create-returns).

**Table 29** Returns<a id="epoll_create-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`EPOLL_EVENT_NUM`|`>=0`|File descriptor of the epoll instance (`epfd`)|

## epoll_ctl

**Definition**

```c
int epoll_ctl(int epfd, int op, int fd, struct epoll_event *event);
```

**Description**

Controls epoll events.

**Constraints**

N/A

**Parameters**

See [**Table 30** Parameters](#epoll_ctl-parameters).

**Table 30** Parameters<a id="epoll_ctl-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`epfd`|I|`>0`|int|File descriptor of the epoll instance|1.0.0|
|`op`|I|`EPOLL_CTL_ADD`, `EPOLL_CTL_MOD`, `EPOLL_CTL_DEL`|int|Operation to be performed|1.0.0|
|`fd`|I|`>=0`|int|Target file descriptor to be operated|1.0.0|
|`event`|I|valid ptr|struct epoll_event *|Event to listen for|1.0.0|

**Returns**

See [**Table 31** Returns](#epoll_ctl-returns).

**Table 31** Returns<a id="epoll_ctl-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SOCKET_OK`|`=0`|Success|

## epoll_wait

**Definition**

```c
int epoll_wait(int epfd, struct epoll_event *events, int maxevents, int timeout);
```

**Description**

Waits for I/O events on an epoll instance.

**Constraints**

N/A

**Parameters**

See [**Table 32** Parameters](#epoll_wait-parameters).

**Table 32** Parameters<a id="epoll_wait-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`epfd`|I|`>=0`|int|File descriptor of the epoll instance|1.0.0|
|`events`|I|valid array|struct epoll_event *|Array to receive events from the kernel|1.0.0|
|`maxevents`|I|`>0`|int|Maximum number of events that can be handled in a single call|1.0.0|
|`timeout`|I|`>=0` or `-1`|int|Wait timeout interval, in milliseconds. The value `-1` indicates infinite waiting.|1.0.0|

**Returns**

See [**Table 33** Returns](#epoll_wait-returns).

**Table 33** Returns<a id="epoll_wait-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`EPOLL_TIMEO`|`=0`|Timeout|
|`EPOLL_EVENT_NUM`|`>0`|Number of file descriptors that are ready|

## shutdown

**Definition**

```c
int shutdown(int fd, int how);
```

**Description**

Closes the read, write, or read/write direction of a socket.

**Constraints**

`fd` must be a valid socket file descriptor.

**Parameters**

See [**Table 34** Parameters](#shutdown-parameters).

**Table 34** Parameters<a id="shutdown-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`how`|I|`SHUT_RD`, `SHUT_WR`, `SHUT_RDWR`|int|Shutdown direction|1.0.0|

**Returns**

See [**Table 35** Returns](#shutdown-returns).

**Table 35** Returns<a id="shutdown-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`HLC_OK`|`=0`|Success|

## getpeername

**Definition**

```c
int getpeername(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**Description**

Obtains the peer address.

**Constraints**

`fd` must be a valid and connected socket.

**Parameters**

See [**Table 36** Parameters](#getpeername-parameters).

**Table 36** Parameters<a id="getpeername-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|Peer address information|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|Length of the peer address information structure|1.0.0|

**Returns**

See [**Table 37** Returns](#getpeername-returns).

**Table 37** Returns<a id="getpeername-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`HLC_OK`|`=0`|Success|

## poll

**Definition**

```c
int poll(struct pollfd *fds, nfds_t nfds, int timeout);
```

**Description**

Checks a set of file descriptors and returns the number of file descriptors that are ready (readable, writable, or in an exception state).

**Constraints**

N/A

**Parameters**

See [**Table 38** Parameters](#poll-parameters).

**Table 38** Parameters<a id="poll-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fds`|I/O|valid array|struct pollfd *|File descriptors and requested events; populated with actual occurred events (`revents`) on return|1.0.0|
|`nfds`|I|`>0`|nfds_t|Number of elements in the `fds` array|1.0.0|
|`timeout`|I|`>=0` or `-1`|int|Wait timeout interval, in milliseconds. The value `-1` indicates infinite waiting.|1.0.0|

**Returns**

See [**Table 39** Returns](#poll-returns).

**Table 39** Returns<a id="poll-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|-|`0`|Timeout|
|`READY_FD_NUM`|`>0`|Success: number of file descriptors that are ready|

## ppoll

**Definition**

```c
int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *tmo_p,
          const sigset_t *sigmask);
```

**Description**

Similar to `poll()`, but uses `timespec` to provide nanosecond precision and allows temporarily replacing the signal mask during the wait.

**Constraints**

N/A

**Parameters**

See [**Table 40** Parameters](#ppoll-parameters).

**Table 40** Parameters<a id="ppoll-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fds`|I/O|valid array|struct pollfd *|File descriptors and requested events; populated with actual occurred events (`revents`) on return|1.0.0|
|`nfds`|I|`>0`|nfds_t|Number of elements in the `fds` array|1.0.0|
|`tmo_p`|I|NULL or valid ptr|const struct timespec *|Wait timeout interval. The value NULL indicates infinite waiting.|1.0.0|
|`sigmask`|I|NULL or valid ptr|const sigset_t *|Signal mask used temporarily during the wait|1.0.0|

**Returns**

See [**Table 41** Returns](#ppoll-returns).

**Table 41** Returns<a id="ppoll-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|-|`0`|Timeout|
|`READY_FD_NUM`|`>0`|Success: number of file descriptors that are ready|

## epoll_create1

**Definition**

```c
int epoll_create1(int flags);
```

**Description**

Creates an epoll instance and sets flags.

**Constraints**

Currently, the value of `flags` can only be `0`.

**Parameters**

See [**Table 42** Parameters](#epoll_create1-parameters).

**Table 42** Parameters<a id="epoll_create1-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`flags`|I|`0`|int|Flags of the epoll instance|1.0.0|

**Returns**

See [**Table 43** Returns](#epoll_create1-returns).

**Table 43** Returns<a id="epoll_create1-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`VALID_FD`|`>=0`|Success. A non-negative file descriptor is returned.|

## epoll_pwait

**Definition**

```c
int epoll_pwait(int epfd, struct epoll_event *events, int maxevents,
                int timeout, const sigset_t *sigmask);
```

**Description**

`epoll_wait` with signal mask.

**Constraints**

`epfd` must be a valid epoll descriptor.

**Parameters**

See [**Table 44** Parameters](#epoll_pwait-parameters).

**Table 44** Parameters<a id="epoll_pwait-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`epfd`|I|`>=0`|int|File descriptor of the epoll instance|1.0.0|
|`events`|I|valid array|struct epoll_event *|Array to receive events from the kernel|1.0.0|
|`maxevents`|I|`>0`|int|Maximum number of events that can be handled in a single call|1.0.0|
|`timeout`|I|`>=0` or `-1`|int|Wait timeout interval, in milliseconds. The value `-1` indicates infinite waiting.|1.0.0|
|`sigmask`|I|NULL or valid ptr|const sigset_t *|Signal mask used temporarily during the wait|1.0.0|

**Returns**

See [**Table 45** Returns](#epoll_pwait-returns).

**Table 45** Returns<a id="epoll_pwait-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`READY_EVENT_NUM`|`>=0`|Success. The number of ready events is returned.|

## read

**Definition**

```c
ssize_t read(int fd, void *buf, size_t count);
```

**Description**

Reads data.

**Constraints**

`fd` must be an open and readable file descriptor (must not be a directory).

**Parameters**

See [**Table 46** Parameters](#read-parameters).

**Table 46** Parameters<a id="read-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|File descriptor|1.0.0|
|`buf`|O|valid ptr|void *|Pointer to the buffer that carries data|1.0.0|
|`count`|I|`>=0`|size_t|Expected number of bytes to read|1.0.0|

**Returns**

See [**Table 47** Returns](#read-returns).

**Table 47** Returns<a id="read-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`READ_SIZE`|`>=0`|Success: number of read bytes (0 indicates EOF)|

## write

**Definition**

```c
ssize_t write(int fd, const void *buf, size_t count);
```

**Description**

Writes data.

**Constraints**

`fd` must be an open and writable file descriptor.

**Parameters**

See [**Table 48** Parameters](#write-parameters).

**Table 48** Parameters<a id="write-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|File descriptor|1.0.0|
|`buf`|I|valid ptr|const void *|Pointer to the data to be written|1.0.0|
|`count`|I|`>=0`|size_t|Number of bytes to be written|1.0.0|

**Returns**

See [**Table 49** Returns](#write-returns).

**Table 49** Returns<a id="write-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`WRITE_SIZE`|`>0`|Success: number of written bytes|

## fork

**Definition**

```c
pid_t fork(void);
```

**Description**

Creates a child process that is nearly identical to the calling process by duplicating the address space, file descriptor table, signal handling, and other attributes. It returns the child process PID in the parent process, returns 0 in the child process, and returns -1 on failure.

**Constraints**

N/A

**Parameters**

None

**Returns**

See [**Table 50** Returns](#fork-returns).

**Table 50** Returns<a id="fork-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|-|`>=0`|Success: It returns the child process PID in the parent process and 0 in the child process.|

## dup

**Definition**

```c
int dup(int oldfd);
```

**Description**

Duplicates the file descriptor `oldfd` and returns the lowest-numbered unused file descriptor in the calling process.

**Constraints**

`oldfd` must be a valid, open file descriptor.

**Parameters**

See [**Table 51** Parameters](#dup-parameters).

**Table 51** Parameters<a id="dup-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`oldfd`|I|`0` to `max_fd_num`|int|File descriptor to duplicate|1.0.0|

**Returns**

See [**Table 52** Returns](#dup-returns).

**Table 52** Returns<a id="dup-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`fd`|`>=0`|Success: newly allocated file descriptor|

## dup2

**Definition**

```c
int dup2(int oldfd, int newfd);
```

**Description**

Duplicates the file descriptor `oldfd` to `newfd` and closes `newfd` if necessary.

**Constraints**

`oldfd` must be a valid, open file descriptor; if it is invalid, the call fails and does not close `newfd`.

**Parameters**

See [**Table 53** Parameters](#dup2-parameters).

**Table 53** Parameters<a id="dup2-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`oldfd`|I|`0` to `max_fd_num`|int|File descriptor to duplicate|1.0.0|
|`newfd`|I|`0` to `max_fd_num`|int|Target file descriptor|1.0.0|

**Returns**

See [**Table 54** Returns](#dup2-returns).

**Table 54** Returns<a id="dup2-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`fd`|`>=0`|Success: specified target file descriptor|

## dup3

**Definition**

```c
int dup3(int oldfd, int newfd, int flags);
```

**Description**

`dup2` with flags.

**Constraints**

`oldfd` must be a valid, open file descriptor.

**Parameters**

See [**Table 55** Parameters](#dup3-parameters).

**Table 55** Parameters<a id="dup3-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`oldfd`|I|`0` to `max_fd_num`|int|File descriptor to duplicate|1.0.0|
|`newfd`|I|`0` to `max_fd_num`|int|Target file descriptor|1.0.0|
|`flags`|I|`0`, `O_CLOEXEC`|int|Flag bit|1.0.0|

**Returns**

See [**Table 56** Returns](#dup3-returns).

**Table 56** Returns<a id="dup3-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`fd`|`>=0`|Success: specified target file descriptor|

## writev

**Definition**

```c
ssize_t writev(int fd, const struct iovec *iov, int iovcnt);
```

**Description**

Vectored write; writes the contents of multiple buffers sequentially.

**Constraints**

`fd` must be an open and writable file descriptor.

**Parameters**

See [**Table 57** Parameters](#writev-parameters).

**Table 57** Parameters<a id="writev-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|File descriptor|1.0.0|
|`iov`|I|valid array|const struct iovec *|Array of buffers containing data to write|1.0.0|
|`iovcnt`|I|`>0`|int|Number of elements in the buffer array|1.0.0|

**Returns**

See [**Table 58** Returns](#writev-returns).

**Table 58** Returns<a id="writev-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`WRITE_SIZE`|`>=0`|Success: number of written bytes|

## readv

**Definition**

```c
ssize_t readv(int fd, const struct iovec *iov, int iovcnt);
```

**Description**

Vectored read; reads data into multiple buffers sequentially.

**Constraints**

`fd` must be an open and readable file descriptor.

**Parameters**

See [**Table 59** Parameters](#readv-parameters).

**Table 59** Parameters<a id="readv-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|File descriptor|1.0.0|
|`iov`|O|valid array|const struct iovec *|Array of buffers to receive read data|1.0.0|
|`iovcnt`|I|`>0`|int|Number of elements in the buffer array|1.0.0|

**Returns**

See [**Table 60** Returns](#readv-returns).

**Table 60** Returns<a id="readv-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_ERR`|`-1`|Failed, and `errno` is set.|
|`READ_SIZE`|`>=0`|Success: number of read bytes (0 indicates EOF)|

## sendmsg

**Definition**

```c
ssize_t sendmsg(int fd, const struct msghdr *message, int flags);
```

**Description**

Sends data described by `msg` over a socket. A message can consist of multiple buffers and carry auxiliary data according to the protocol.

**Constraints**

`fd` must be a valid socket descriptor, and the connection state must meet the requirements of the corresponding protocol.

**Parameters**

See [**Table 61** Parameters](#sendmsg-parameters).

**Table 61** Parameters<a id="sendmsg-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`message`|I|valid ptr|const struct msghdr *|Description of the message to be sent|1.0.0|
|`flags`|I|`>=0`|int|Flag bit|1.0.0|

**Returns**

See [**Table 62** Returns](#sendmsg-returns).

**Table 62** Returns<a id="sendmsg-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SENT_NUM`|`>=0`|Success. The number of sent bytes is returned.|

## recvmsg

**Definition**

```c
ssize_t recvmsg(int fd, struct msghdr *message, int flags);
```

**Description**

Receives data from a socket, stores the data in multiple buffers specified by `msg`, and returns the source address, auxiliary data, and message flag.

**Constraints**

`fd` must be a valid socket descriptor, and the connection state must meet the requirements of the corresponding protocol.

**Parameters**

See [**Table 63** Parameters](#recvmsg-parameters).

**Table 63** Parameters<a id="recvmsg-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`message`|O|valid ptr|struct msghdr *|Description of the received message|1.0.0|
|`flags`|I|`>=0`|int|Flag bit|1.0.0|

**Returns**

See [**Table 64** Returns](#recvmsg-returns).

**Table 64** Returns<a id="recvmsg-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`RECVD_NUM`|`n`|Message length (bytes)|
|`SOCKET_EOF`|`0`|End of a message|
|`SOCKET_ERR`|`-1`|Failure|

## sendmmsg

**Definition**

```c
int sendmmsg(int fd, struct mmsghdr *msgvec, unsigned int vlen, int flags);
```

**Description**

Sends multiple messages described by `msgvec` in order in a single call.

**Constraints**

The TCP/UDP connection is successful.

**Parameters**

See [**Table 65** Parameters](#sendmmsg-parameters).

**Table 65** Parameters<a id="sendmmsg-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`msgvec`|I|valid array|struct mmsghdr *|Array of messages to be sent|1.0.0|
|`vlen`|I|`>0`|unsigned int|Number of elements in the message array|1.0.0|
|`flags`|I|`>=0`|int|Flag bit|1.0.0|

**Returns**

See [**Table 66** Returns](#sendmmsg-returns).

**Table 66** Returns<a id="sendmmsg-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`SOCKET_ERR`|`-1`|Failure|
|`SENT_NUM`|`>=0`|Number of sent messages, which may be less than `vlen`|

## recvmmsg

**Definition**

```c
int recvmmsg(int sockfd, struct mmsghdr *msgvec, unsigned int vlen, int flags,
             struct timespec *timeout);
```

**Description**

Receives messages in batches from a socket in a single call. The return value indicates the number of receive result entries. Each data length is recorded in the corresponding `msg_len`, and a relative timeout can be specified.

**Constraints**

N/A

**Parameters**

See [**Table 67** Parameters](#recvmmsg-parameters).

**Table 67** Parameters<a id="recvmmsg-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`sockfd`|I|`>=0`|int|Socket descriptor for receiving data|1.0.0|
|`msgvec`|I/O|Valid memory address|struct mmsghdr *|Input receive buffer information, with each `msg_len` and the receive results in `msg_hdr` returned as output|1.0.0|
|`vlen`|I|`>=0`|unsigned int|Maximum number of receive result entries|1.0.0|
|`flags`|I|`>=0`|int|Flags passed to the function|1.0.0|
|`timeout`|I/O|NULL or a valid relative time|struct timespec *|Input wait duration|1.0.0|

**Returns**

See [**Table 68** Returns](#recvmmsg-returns).

**Table 68** Returns<a id="recvmmsg-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`RECVD_NUM`|`n`|Number of receive result entries, which may be less than `vlen`|
|`SOCKET_EOF`|`0`|End of a message|
|`SOCKET_ERR`|`-1`|Failure|

## getsockname

**Definition**

```c
int getsockname(int fd, struct sockaddr *sa, socklen_t *p_sa_len);
```

**Description**

Obtains the current local address of a socket, writes the address information to the buffer pointed to by `sa`, and returns the actual address length through `p_sa_len`.

**Constraints**

`fd` must be a valid socket file descriptor.

**Parameters**

See [**Table 69** Parameters](#getsockname-parameters).

**Table 69** Parameters<a id="getsockname-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`0` to `max_fd_num`|int|Socket file descriptor|1.0.0|
|`sa`|O|valid ptr|struct sockaddr *|Local address information|1.0.0|
|`p_sa_len`|I/O|valid ptr|socklen_t *|Length of the address information structure|1.0.0|

**Returns**

See [**Table 70** Returns](#getsockname-returns).

**Table 70** Returns<a id="getsockname-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_OK`|`0`|Success|
|`HLC_ERR`|`-1`|Failure|

## fcntl

**Definition**

```c
int fcntl(int fd, int cmd, ...);
```

**Description**

Performs the control operation specified by `cmd` on the file descriptor `fd`, including duplicating the file descriptor, obtaining or setting the descriptor flag, obtaining or setting the file status flag, and performing file lock operations.

**Constraints**

N/A

**Parameters**

See [**Table 71** Parameters](#fcntl-parameters).

**Table 71** Parameters<a id="fcntl-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|File descriptor to be operated|1.0.0|
|`cmd`|I|See `fcntl` command values.|int|Control command to execute|1.0.0|
|`...`|I/O|Depends on `cmd`.|Variadic|Command arguments|1.0.0|

**Returns**

See [**Table 72** Returns](#fcntl-returns).

**Table 72** Returns<a id="fcntl-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_OK`|`>=0`|Success|
|`HLC_ERR`|`-1`|Failure|

## fcntl64

**Definition**

```c
int fcntl64(int fd, int cmd, ...);
```

**Description**

Performs the control operation specified by `cmd` on the file descriptor `fd`, including duplicating the file descriptor, obtaining or setting the descriptor flag, obtaining or setting the file status flag, and performing file lock operations. 64-bit version of `fcntl`.

**Constraints**

N/A

**Parameters**

See [**Table 73** Parameters](#fcntl64-parameters).

**Table 73** Parameters<a id="fcntl64-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|File descriptor to be operated|1.0.0|
|`cmd`|I|See `fcntl` command values.|int|Control command to execute|1.0.0|
|`...`|I/O|Depends on `cmd`.|Variadic|Command arguments|1.0.0|

**Returns**

See [**Table 74** Returns](#fcntl64-returns).

**Table 74** Returns<a id="fcntl64-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_OK`|`>=0`|Success|
|`HLC_ERR`|`-1`|Failure|

## ioctl

**Definition**

```c
int ioctl(int fd, unsigned long int op, ...);
```

**Description**

Performs a specified operation on the device, socket, or other control-capable object referred to by the file descriptor `fd`.

**Constraints**

`fd` must be a valid, open file descriptor.

**Parameters**

See [**Table 75** Parameters](#ioctl-parameters).

**Table 75** Parameters<a id="ioctl-parameters"></a>

|Parameter|Input/Output|Value Range|Data Type|Description|Version|
|--|--|--|--|--|--|
|`fd`|I|`>=0`|int|File descriptor to be operated|1.0.0|
|`op`|I|See specific command definitions.|unsigned long int|Control command to execute|1.0.0|
|`...`|I/O|Depends on `op`.|Variadic|Command arguments|1.0.0|

**Returns**

See [**Table 76** Returns](#ioctl-returns).

**Table 76** Returns<a id="ioctl-returns"></a>

|Return Code|Return Value|Description|
|--|--|--|
|`HLC_OK`|`>=0`|Success|
|`HLC_ERR`|`-1`|Failure|

## Acronyms and Abbreviations

| Acronym/Abbreviation| Full Spelling| Description|
| --- | --- | --- |
| HLC | Hyper-Lowlatency-Communication | Ultra-fast in-memory middleware for core securities trading systems|
| IPC | Inter-Process Communication | Inter-process communication|
| UB | UnifiedBus| UnifiedBus|
| UBSE | UB_Service_Engine | UB Service Engine|
| UBSM | UB_Service_Memory | UB Service Memory|
| SHM | Shared Memory | Shared memory|
| RTT | Round-Trip Time | Round-trip time, which is the time from when data is sent from the sender to when the sender receives an acknowledgment after the data is processed by the receiver and returned to the sender.|

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|
