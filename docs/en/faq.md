# FAQs

This document provides solutions to frequently asked questions (FAQs) about using HLC.

## Link Setup

### Failed to Create Shared Memory

**Question**

Failed to create shared memory during link setup.

**Answer**

1. Check the HLC logs to confirm that creation failed because shared memory was not cleaned up.
2. Query the shared memory status and wait until its reference count drops to zero (indicated by an empty `borrow_node`), and cleanup completes. After the output displays `INFO: The borrow detail information is empty`, retry link setup.

   ```bash
   ubsectl display memory -t borrow_detail
   ```

### Link Setup Failed Due to Non-Blocking Mode Being Set on Both Ends

**Question**

Link setup fails when both ends are set to `nonblock`.

**Answer**

Avoid unintended scenarios where both ends are set to `nonblock`. If this configuration is required, ensure that `accept` is executed first.

### Connection Timed Out; Shared Memory Not Removed

**Question**

Connection timed out, waiting for the peer timed out, and shared memory was not removed.

**Answer**

Increase the values of the configuration items related to connection timeout and resource cleanup waiting in the configuration file. The connection timeout is specified by `connect_timeout` (unit: second; value range: 10 to 30).

## Link Teardown

### File Descriptor Not Removed After Peer Disconnection

**Question**

After one peer disconnects, the file descriptor on the other peer is not removed immediately.

**Answer**

This is the current design policy. After one peer disconnects, the status of the disconnected peer is set to unavailable, but the file descriptor is not removed immediately. The file descriptor is cleared by the subsequent disconnection process or heartbeat timeout.

## Send/Receive

### No recv Readiness Notification on Server in epoll Edge-Triggered Mode

**Question**

In epoll edge-triggered mode, after a non-blocking client sends a `send` request, the server does not receive a readiness notification for `recv`.

**Answer**

In `epoll` mode, the client can directly establish a connection using `connect`. Do not manually run `accept` on the server. Otherwise, the file descriptor will not be recorded by epoll.

### send/recv Still Succeeds When Data Exceeds Buffer Length

**Question**

`send`/`recv` still returns success when the data length exceeds the buffer size.

**Answer**

If you expect `send`/`recv` to return an error on overflow on one side, set that side to `nonblock` mode. It is recommended to keep the other side in `block` mode to control timing. Execute `recv` on the other side after a `send` overflow error occurs.

### send Fails on Large Data When Receiver Does Not Receive

**Question**

`send` fails when transmitting a large amount of data while the receiver is not receiving.

**Answer**

Even when the receiver does not receive data, the sender can still write to shared memory via `send`. Before writing, the required space is calculated; if the remaining writable space in shared memory is greater than or equal to the requirement, the write succeeds; otherwise, it fails. This is inherent behavior of a shared memory ring buffer. Increase `data_queue_size` or throttle the send/receive rate to match the workload.

## Other Issues

### HLC Support in TrustRuntime

**Question**

Can HLC run in TrustRuntime?

**Answer**

HLC can run in TrustRuntime, but this will cause the HLC latency to deteriorate. For details about the deployment process, see the open-source practice of the trust chain in the openEuler community: [TrustRuntime User Guide](https://atomgit.com/openeuler/trustruntime/blob/master/docs/user-guide.md)

## Change History

| Version| Date| Description|
| --- | --- |---|
| 01| 2026-12-30 | This is the first official release.|
