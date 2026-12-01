# 饺子游 · Dumpling Go BLE 传输

固件使用 ESP-IDF 5.5 的 NimBLE，挂件是单连接外设和 GATT Server。iPhone、Android 或通用 GATT 调试 App 可以作为中心设备。设备名 `Dumpling Go` 位于扫描响应，自定义服务 UUID 位于广播包中。

## GATT v1

主服务 UUID 为 `f1c5e400-10a7-41f1-8d4d-2d1dec5a1760`。

| 特征 | UUID | 属性 | 方向 |
| --- | --- | --- | --- |
| Device Info | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1761` | Read | 挂件 → 中心设备，公开 |
| Control | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1762` | Write With Response 与 Indicate | 双向，经认证和加密 |
| Audio Up | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1763` | Notify | 挂件 → 中心设备，经认证和加密 |
| Audio Down | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1764` | Write Without Response | 中心设备 → 挂件，经认证和加密 |

Device Info 的原始字节为 `4a 5a 01 00 f4 00 03 00`。前两字节是固定标识 `JZ`，随后是传输主次版本 `1.0`，再后是小端 `uint16` 的单包上限 `244` 和小端 `uint16` 的能力位图。能力位 0 表示控制与音频要求链路加密，位 1 表示应用支持通过扩展 HELLO 协商自动语种方向。Device Info 不含硬件序列号和会话数据。

Control 与音频每次操作传输一个 1 至 `min(ATT_MTU − 3, 244)` 字节的 GATT value。默认 MTU 23 时只能发送 20 字节。双方用实际链路大小限制分片，控制类型、语言、文本、分片、序号、音频编解码和端到端流控由应用协议处理。Indicate 的确认表示中心设备的 BLE 栈已接收，可用于安排下一次 Indicate。语义执行确认由应用定义。

## 调试和配对

1. 用通用 GATT App 扫描 `Dumpling Go` 或按主服务 UUID 过滤。连接后可直接读 Device Info。
2. 启用 Control 的 Indicate。外设收到订阅后请求 LE Secure Connections Numeric Comparison。比较手机系统提示和挂件显示的六位数字，匹配时在两端都确认。数字不匹配时拒绝。控制和音频要求认证及 128 位加密密钥。
3. 等待配对完成后，用 Write With Response 测试 Control。要接收音频上行，另行订阅 Audio Up。下行音频用 Write Without Response。
4. 手动断开并再次连接，重复订阅和数字比较。当前回合由固件应用作废，新的连接取得新的 `generation`，旧连接排队的音频和控制值会被丢弃。仍然保持物理连接时，如果已就绪的认证、加密状态或任一订阅失效，也会更新 `generation`，恢复链路后须重新握手。

通用调试 App 可在前台执行这些操作。写入的控制命令和音频是否触发录音、播报或回包，由固件应用状态机决定。

## 固件接口

- 先初始化 NVS，再调用 `jz_ble_init`。`jz_ble_get_link` 返回连接、加密、认证、订阅、MTU 和 `generation` 的快照。`pairing_pending` 时显示 `pairing_number`，由 `jz_ble_confirm_pairing` 提交显示时的代数、数字和决定。认证完成以前禁止传输控制与音频。
- `jz_ble_event_callback_t` 在 NimBLE host 任务上执行。立即复制接收值并尝试入应用队列，收到即接受时返回 `true`。队列满时返回 `false`，Control 的带确认写入会收到 ATT 资源不足。音频下行的无确认写入需要应用层流控和序号检测。
- `jz_ble_send_control` 和 `jz_ble_send_audio` 将字节复制到本地发送队列。`ESP_OK` 表示本地队列接受，`ESP_ERR_TIMEOUT` 表示队列已满或上一条控制指示仍在途。调用方需要传入产生数据时对应的 `generation`，避免旧结果被发送给重连后的设备。
- `JZ_BLE_EVENT_CONTROL_TX_DONE` 在收到 ATT 指示确认或发送失败后触发。旧代数的完成事件会被丢弃，调用方检测到代数变化后须清空自己的等待状态。仍在等待底层确认时，新的控制发送会返回 `ESP_ERR_TIMEOUT`。
- BLE 栈短时资源不足时，固件限次重试队首包，保持原来的分片顺序。`JZ_BLE_EVENT_AUDIO_TX_FAILED` 在当前代数的音频最终未能交给 BLE 栈时触发，回调可读取失败的包。
- `jz_ble_disconnect(generation)` 将断链请求交给 BLE host 任务，独立于音频发送队列。`ESP_OK` 表示请求已绑定到当前物理连接，订阅变化导致会话代数更新后仍会执行。协议栈或控制器暂忙时，每 500 ms 重试一次，最多重试六次。控制器接受断开以后，挂件最多等待 35 秒的 GAP 断开事件。超过重试次数或等待期限时重置 BLE host，期间暂停受保护收发。物理连接结束或 host 重置会清除旧请求，调用方通过链路快照确认断开。

ESP-IDF 5.5.5 自带 NimBLE 从 `BLE_GAP_EVENT_PASSKEY_ACTION` 传递 `BLE_SM_IOACT_NUMCMP` 的六位比较值，设备的选择由 `ble_sm_inject_io` 提交。其 GATT CCCD 权限由独立的通知／指示安全标志控制，订阅可用于发起认证。 [NimBLE 安全管理实现](https://github.com/espressif/esp-nimble/blob/685675c0128deafdd201c9eb82e61d227364646c/nimble/host/src/ble_sm.c) · [NimBLE CCCD 权限](https://github.com/espressif/esp-nimble/blob/685675c0128deafdd201c9eb82e61d227364646c/nimble/host/src/ble_gatts.c)

## 断线重连测试

在仓库根目录编译生产传输代码与主机测试。测试通过虚拟时钟、固定队列和人工 GAP 事件复现 22 种路径，共 2,640 轮、2,880 条模拟物理连接。覆盖短时资源不足、配对拒绝及超时、重用连接句柄、旧代指示确认、反复订阅、丢失 GAP 断开事件、host reset 与广播重试。实际蓝牙射频、协议栈调度和手机系统配对提示需要硬件验证。

```sh
cc -std=c11 -Wall -Wextra -Werror -pedantic -DJZ_BLE_HOST_TEST \
  -Ifirmware/components/jz_ble/tests -Ifirmware/components/jz_ble/include \
  firmware/components/jz_ble/jz_ble.c firmware/components/jz_ble/tests/test_ble.c \
  -o /tmp/dumpling-go-ble-test
/tmp/dumpling-go-ble-test
```

单独运行 `/tmp/dumpling-go-ble-test disconnect-bounce` 可复现断链请求和退订重订交错的用例。`/tmp/dumpling-go-ble-test disconnect-bounce-busy` 会同时注入两次暂时性断链错误，验证无需上层重新提交即可按时恢复。`/tmp/dumpling-go-ble-test disconnect-stall` 验证重试上限、断开事件丢失，以及旧定时器回调在句柄复用和时钟回绕时的处理。
