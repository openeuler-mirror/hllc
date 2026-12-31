# 常见问题

本文档提供使用 HLLC 过程中的常见问题及解决方法。

## 建链场景常见问题

### 共享内存创建失败

**问题**

建链时共享内存创建失败。

**回答**

1. 查看 HLLC 日志，确认是共享内存未被清理导致创建失败。
2. 查询共享内存，等待其引用降为零（即 `borrow_node` 为空）并清理完成，回显 `INFO: The borrow detail information is empty` 后，再重新建链即可成功。

   ```bash
   ubsectl display memory -t borrow_detail
   ```

### 双端均设置为 nonblock 导致建链失败

**问题**

通信两端都设置为 `nonblock` 时建链失败。

**回答**

服务端先执行 `listen`。若 `accept` 返回 `-1` 且 `errno` 为 `EAGAIN`，待监听 fd 可读后重试。客户端 `connect` 返回 `-1` 且 `errno` 为 `EINPROGRESS` 时，可通过 `getsockopt` 查询 `SO_ERROR` 获取建链结果。

### 建链超时、共享内存未删除

**问题**

建链超时、等待对端超时，共享内存未删除。

**回答**

适当增大配置文件中与建链超时、资源清理等待相关的配置项取值。建链超时对应 `connect_timeout`（单位秒，取值范围 10 ~ 30）。

## 断链场景常见问题

### 一端断链后另一端 fd 没有删除

**问题**

一端断链后，另一端的 fd 没有立即删除。

**回答**

这是当前的设计策略——一端断链后对端状态被设置为不可用，但不会立刻删除 fd，链路资源由后续的断链流程或心跳超时清理。应用仍需调用 `close` 释放本端 fd。

## 收发场景常见问题

### epoll/ET 下服务端没有 recv 就绪提示

**问题**

epoll/ET 模式下，非阻塞客户端发送 `send` 请求后，服务端没有收到需要 `recv` 的就绪提示。

**回答**

`hlcperf` 的 epoll 模式自动完成accept，无需重复输入 `accept` 命令，否则会导致 fd 未被 epoll 记录。普通应用收到侦听 fd 的可读事件后，需调用 `accept`，再将返回的通信 fd 注册到 epoll。

### send/recv 超出 buffer 长度仍然成功

**问题**

`send`/`recv` 的数据超出 buffer 长度时调用仍然返回成功。

**回答**

TCP 按字节流收发。若一次 `recv` 未收完数据，请按实际返回的字节数继续读取。设置 `nonblock` 不会改变接收缓冲区大小。

### 接收端不接收时 send 大量数据失败

**问题**

接收端不接收时 send 大量数据失败

**回答**

即使接收端不接收数据，发送端 `send` 仍可向共享内存写入。写入前会计算本次写入所需空间，若共享内存中剩余可写空间不小于该需求则写入成功。空间不足时，TCP 阻塞发送会等待，非阻塞发送或等待超时会返回 `-1`，并将 `errno` 设为 `EAGAIN`。这是共享内存环形缓冲的固有行为，需通过增大 `data_queue_size` 或控制收发速率来匹配业务。

## 其他问题

### HLLC 是否支持在 TrustRuntime 下运行

**问题**

HLLC 是否支持在 TrustRuntime 下运行？

**回答**

HLLC 支持在 TrustRuntime 下运行，但会造成 HLLC 时延性能劣化。部署流程请参考 openEuler 社区的信任环开源实践《[TrustRuntime 使用指南](https://atomgit.com/openeuler/trustruntime/blob/master/docs/user-guide.md)》。

## 修订记录

| 文档版本| 发布日期 | 修改说明 |
| --- | --- |---|
| 01| 2026-12-30 | 第一次正式发布。 |
