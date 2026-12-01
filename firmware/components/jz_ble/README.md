# 饺子游 · Dumpling Go BLE 传输

固件使用 ESP-IDF 5.5 的 NimBLE，挂件是单连接外设和 GATT Server。iPhone App 或通用 GATT 调试 App 是中心设备。设备名 `Dumpling Go` 位于扫描响应，自定义服务 UUID 位于广播包中。

## GATT v1

主服务 UUID 为 `f1c5e400-10a7-41f1-8d4d-2d1dec5a1760`。

| 特征 | UUID | 属性 | 方向 |
| --- | --- | --- | --- |
| Device Info | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1761` | Read | 挂件 → 中心设备，公开 |
| Control | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1762` | Write With Response 与 Indicate | 双向，加密 |
| Audio Up | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1763` | Notify | 挂件 → 中心设备，加密 |
| Audio Down | `f1c5e400-10a7-41f1-8d4d-2d1dec5a1764` | Write Without Response | 中心设备 → 挂件，加密 |

Device Info 的原始字节为 `4a 5a 01 00 f4 00 01 00`。前两字节是固定标识 `JZ`，随后是传输主次版本 `1.0`，再后是小端 `uint16` 的单包上限 `244` 和小端 `uint16` 的能力位图。能力位 0 表示控制与音频要求链路加密。Device Info 不含硬件序列号和会话数据。

Control 与音频每次操作传输一个 1 至 `min(ATT_MTU − 3, 244)` 字节的 GATT value。默认 MTU 23 时只能发送 20 字节。双方用实际链路大小限制分片，控制类型、语言、文本、分片、序号、音频编解码和端到端流控由应用协议处理。Indicate 的确认表示中心设备的 BLE 栈已接收，可用于安排下一次 Indicate。语义执行确认由应用定义。

## 调试和配对

1. 用通用 GATT App 扫描 `Dumpling Go` 或按主服务 UUID 过滤。连接后可直接读 Device Info。
2. 启用 Control 的 Indicate。外设收到订阅后发起加密，手机出现配对提示时确认。原型采用 Just Works，可协商 LE Secure Connections，每次连接重新建立加密。设备不会保存绑定密钥，也没有已授权手机名单。Just Works 提供链路加密，配对时没有中间人防护。
3. 等待加密成功后，用 Write With Response 测试 Control。要接收音频上行，另行订阅 Audio Up。下行音频用 Write Without Response。
4. 手动断开并再次连接，重复订阅和配对。当前回合由固件应用作废，新的连接取得新的 `generation`，旧连接排队的音频和控制值会被丢弃。仍然保持物理连接时，如果已就绪的加密状态或任一订阅失效，也会更新 `generation`，恢复订阅后须重新握手。

通用调试 App 可在前台执行这些操作。组件不依赖 iPhone App、锁屏唤醒或持久后台运行。写入的控制命令和音频是否触发录音、播报或回包，由固件应用状态机决定。

## 固件接口

- 先初始化 NVS，再调用 `jz_ble_init`。`jz_ble_get_link` 返回当前连接、加密、订阅、MTU 和 `generation` 的快照。
- `jz_ble_event_callback_t` 在 NimBLE host 任务上执行。立即复制接收值并尝试入应用队列，收到即接受时返回 `true`。队列满时返回 `false`，Control 的带确认写入会收到 ATT 资源不足。音频下行的无确认写入需要应用层流控和序号检测。
- `jz_ble_send_control` 和 `jz_ble_send_audio` 将字节复制到本地发送队列。`ESP_OK` 表示本地队列接受，`ESP_ERR_TIMEOUT` 表示队列已满或上一条控制指示仍在途。调用方需要传入产生数据时对应的 `generation`，避免旧结果被发送给重连后的设备。
- `JZ_BLE_EVENT_CONTROL_TX_DONE` 在收到 ATT 指示确认或发送失败后触发。旧代数的完成事件会被丢弃，调用方检测到代数变化后须清空自己的等待状态。仍在等待底层确认时，新的控制发送会返回 `ESP_ERR_TIMEOUT`。
- BLE 栈短时资源不足时，固件限次重试队首包，保持原来的分片顺序。`JZ_BLE_EVENT_AUDIO_TX_FAILED` 在当前代数的音频最终未能交给 BLE 栈时触发，回调可读取失败的包。
- `jz_ble_disconnect(generation)` 将断链请求交给 BLE host 任务，独立于音频发送队列。`ESP_OK` 表示本地受理。调用方通过链路快照确认断开，期间可重复提交相同代数的请求。
