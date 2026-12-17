# 记住连接：开机自动协同 设计文档

- 日期：2026-12-14
- 基线版本：`master`（当前 `1.2.12`，含反向隧道与 `BARRIER_READY` 流程）。tudou200 / tudou195 现装 `1.2.7`，上线时两台一起换成本分支构建的包
- 状态：设计已确认，2026-12-14 review 后修订，等待实现

## 1. 背景

原版的键鼠共享（基于内置 barrier）每次都要手动操作：

1. 发起方点「连接」：`ShareHelper::connectToDevice()` 将本机设为 barrier server，发送 `tryShareApply`。
2. 接受方在系统通知里点「接受」：`ShareHelperPrivate::onActionTriggered(accept)` 将本机设为 barrier client。

谁点「连接」谁就是主控端，角色每次连接时临时决定。设置页没有角色选项。

问题：

- 每次开机都要在两台机器上各操作一次。
- 只有一套键鼠时，被控端无法点「接受」，只能借助远程桌面软件。
- 已有心跳机制（RPC 层每 2 秒一次，连续 3 次无响应判定 `RPC_PINGOUT`，上报到 `ShareHelper::onShareExcepted(EX_NETWORK_PINGOUT)`），但掉线后只弹错误框，不会重连。
- 掉线时 `onShareExcepted` 只停隧道，不停 barrier，也不把 `targetDeviceInfo` 从 `Connected` 改回：主控端再次 `connectToDevice` 会被「正在连接其他设备」拦下，被控端会对新请求回 BUSY。重连前必须先清理两端状态（见 5.5）。

## 2. 目标与非目标

目标：

- 用户在一次手动连接中勾选「记住」后，两台机器开机自启时自动按上次方向建立协同。
- 网络中断后自动恢复，无需人工干预。
- 自动接受仅对「IP + 证书指纹 + 方向」全部匹配的设备生效，并且必须由被控端本机明确同意。

非目标：

- 不新增「主控端 / 被控端」设置项，不做屏幕布局编辑。
- 不修改网络协议，不修改 barrier 本身。
- 不支持同时记住多台设备（每台机器只存一条记录）。
- 不处理对方 IP 变化（DHCP 换址后记录失效，需重新手动连接并记住）。
- 非 Linux 平台不提供「总是接受」，因此不能成为被记住的被控端；可作为主控端。

## 3. 用户交互

### 3.1 发起方：记住此连接

点「连接」后弹出的等待窗口（`CooperationTaskDialog` 等待页）增加勾选框：

- 文案：「记住此连接，开机自动连接」
- 默认：若该设备已被记住则勾选，否则不勾选
- 对方接受（`SHARE_CONNECT_COMFIRM`）且 `restartBarrier()` 成功后，若已勾选，写入记录：`role=server`；barrier 启动失败不写入

### 3.2 接受方：总是接受

收到协同请求的系统通知，按钮从「拒绝 / 接受」变为「拒绝 / 接受 / 总是接受」：

- 「接受」：与原版一致，本次连接，不修改记录
- 「总是接受」：等同于「接受」，同时写入记录：`role=client`
- 非 Linux 平台的确认页（`switchConfirmPage`）不改动

### 3.3 设备卡片

- 已记住的设备在卡片上显示「已记住」标签
- 卡片操作区增加「忘记此连接」按钮（仅已记住的设备可见），点击后清除本机记录并停止自动连接
- 自动重连进行中，卡片状态文字显示「正在自动连接…」
- 对方尚未被发现时卡片不存在，此时只靠第 3.4 节通知提示状态
- 「忘记此连接」点击后立即刷新卡片（去掉标签、隐藏按钮）；标签、状态文字与设备名同处卡片宽度内，设备名继续用 `elidedText`，不使用固定像素宽度

### 3.4 通知

- 连续失败达到阈值（默认 6 次）时通知一次：「正在等待 "%1" 上线，将自动重试」
- 曾失败后重连成功时通知一次：「已重新连接 "%1"」
- 自动接受成功时沿用原版「连接成功」通知，便于被控端知情
- 自动重连过程中不弹原版的失败对话框（`taskDialog`），避免刷屏

## 4. 数据模型

存储在现有配置 `~/.config/deepin/dde-cooperation/dde-cooperation.json`，通过 `ConfigManager::setAppAttribute` 读写，新增分组：

```json
"RememberedConnection": {
    "role": "server",
    "ip": "192.168.22.195",
    "deviceName": "tudou195",
    "fingerprint": "v2:sha256:...",
    "retryInterval": 10
}
```

| 字段 | 含义 | 校验 |
| --- | --- | --- |
| `role` | 本机角色：`server` 主控端 / `client` 被控端 | 非这两个值视为无记录 |
| `ip` | 对方 IP | 空则视为无记录 |
| `deviceName` | 对方设备名，仅用于显示 | 可为空 |
| `fingerprint` | 对方证书指纹 | `role=client` 时为空则不自动接受 |
| `retryInterval` | 主控端重连检查间隔（秒） | 限制 5~300，超出取默认 10 |

指纹来源：

- 主控端：`handleConnectResult(result, clientprint)` 中的 `clientprint`
- 被控端：`notifyConnectRequest()` 解析出的 `recvServerPrint`

每台机器只保留一条记录，新记录覆盖旧记录。

## 5. 状态流转

### 5.1 主控端（role=server）自动连接

新增 `AutoConnector`（`src/lib/cooperation/core/net/helper/autoconnector.{h,cpp}`），单一职责：决定何时调用 `ShareHelper::connectToDevice()`。

状态：

| 状态 | 含义 | 进入条件 |
| --- | --- | --- |
| `Idle` | 无记录或已暂停 | 无记录 / 本机或对方手动断开 / 对方拒绝 / 用户忘记连接 |
| `Waiting` | 应连接但未连接，等待下一次尝试 | 启动且有记录 / 对方不在线或忙 / 无人响应 / 掉线 |
| `Requesting` | 已发出申请，等待对方回复 | 定时器到点且满足发起条件 |
| `Connected` | 协同中 | `SHARE_CONNECT_COMFIRM` |

事件与转移（区分「对方不在」和「对方在但不同意」，后者不能高频重试，否则被控端会被请求通知刷屏）：

| 事件 | 含义 | 转移 | 下次尝试 |
| --- | --- | --- | --- |
| `onShareExcepted(EX_NETWORK_PINGOUT)` | 掉线 | 先按 5.5 清理，转 `Waiting` | 1 秒后 |
| `SHARE_CONNECT_UNABLE` | 对方不在线/程序未启动 | `Waiting` | `retryInterval` |
| `SHARE_CONNECT_ERR_CONNECTED` | 对方忙（BUSY） | `Waiting` | `retryInterval` |
| `onVerifyTimeout` | 通知已弹出，10 秒无人响应 | `Waiting` | 退避：30s → 60s → 120s → 300s 封顶，成功后复位 |
| `SHARE_CONNECT_REFUSE` | 对方用户点了拒绝 | `Idle` | 暂停到下次启动或手动连接 |
| `handleDisConnectResult` | 对方手动断开（`APPLY_SHARE_STOP`） | `Idle` | 同上 |
| barrier 启动失败 | 本机 `restartBarrier()` 失败 | `Waiting` | `retryInterval` |

- `retryInterval` 下限 5 秒；`Requesting` 期间不发起新申请，由 `confirmTimer`（10 秒）兜底结束本轮。
- 不限总次数，但只有 `UNABLE`/`ERR_CONNECTED`/掉线 按固定间隔重试。

发起条件（全部满足才调用 `connectToDevice`）：

1. 当前没有任何协同会话：`targetDeviceInfo` 为空或不是 `Connected`，且 barrier server/client 均未运行
2. 没有正在等待回复的申请：`confirmTimer` 未运行
3. 本机不在处理他人发来的请求：不满足 `isRecvMode && !isReplied && 距收到请求不足 10 秒`（新增时间戳 `recvRequestAt` 记录收到时刻）

设备信息：开机时对方可能尚未被 `DiscoverController` 发现。优先用 `findDeviceByIP(ip)`；找不到时用记录中的 `ip`、`deviceName` 构造 `DeviceInfo`（与接受路径 `onActionTriggered` 的做法一致），并确认 `setServerConfig(selfinfo, info)` 所需字段齐全。设备上线事件（发现到该 IP）也作为一次立即尝试的触发。

静默模式：自动发起时不显示 `taskDialog`，以下弹窗点在静默模式下全部改走第 3.4 节通知或仅写日志：

- `connectToDevice` 的「正在连接其他设备」分支及等待页
- `handleConnectResult` 的 `UNABLE`、`REFUSE`、`ERR_CONNECTED` 失败页和 `restartBarrier` 失败页
- `onVerifyTimeout` 的失败页
- `onShareExcepted` 的「网络异常」失败页

静默标志只对本轮自动申请有效；用户手动点击连接时清除静默标志，按原版行为显示窗口。

### 5.2 被控端（role=client）自动接受

在 `ShareHelper::notifyConnectRequest()` 解析出 `senderDeviceIp`、`recvServerPrint` 之后、弹通知之前判断，满足全部条件才自动接受：

1. 记录 `role == client`
2. `senderDeviceIp == ip`
3. `fingerprint` 非空且 `recvServerPrint == fingerprint`

满足则直接调用 `onActionTriggered(NotifyAcceptAction)`，并写日志 `Auto accepted remembered device: <ip>`。任一不满足则走原版弹窗。原版「正在协同中则回复 BUSY」的判断保持在最前面，不受影响。

握手兜底：自动接受后启动计时（默认 30 秒，覆盖 `barrierReadyTimer` 等待与直连/隧道探测）。期间 barrier client 未与对方建立连接，则按 5.5 清理并回到 `Connectable`，写日志 `Auto accept rolled back: barrier not connected`。这样伪造请求最多让被控端短暂处于「已连接」，不会长期 BUSY 拒绝真正的主控端。

`PeripheralShareKey` 关闭时：原版接受后不启动 barrier client。自动接受路径在此设置关闭时不自动接受，照常弹窗，避免出现「已连接但键鼠不通」。

### 5.3 方向翻转

- 记录为 `server` 的一方收到该设备的请求：不自动接受，照常弹窗。用户点「总是接受」才覆盖为 `role=client`。
- 对方同时覆盖为 `role=server` 的条件：对方发起时勾选了「记住此连接」。
- 只点「接受」：本次临时反向，记录不变，下次开机仍按旧方向。
- 防止两端都成 `client`：发起方连接一台本机记录为 `role=client` 的设备时，「记住此连接」默认勾选；用户取消勾选并完成连接后，本机记录保持 `client` 不变。接受方点「总是接受」时，若请求方未声明记住（协议中无此信息，无法判断），不做额外提示，由发起方默认勾选规则兜底。

### 5.4 冲突与暂停

- 主控端 `Requesting` 时收到对方的请求：取消本机申请（`cancelShareApply`），转 `Idle` 直到本次会话结束，再按 5.3 处理来访请求。
- 用户手动点「断开」：转 `Idle`，暂停到程序下次启动，或用户再次手动连接该设备。
- 用户点「忘记此连接」：清除记录，转 `Idle`。
- 对方手动断开（收到 `APPLY_SHARE_STOP`，进入 `handleDisConnectResult`）：转 `Idle`，暂停规则同本机手动断开。否则被控端点「断开」后会被立即重连并自动接受，永远断不开。
- 只有心跳超时（`EX_NETWORK_PINGOUT`）才视为掉线，转 `Waiting`。

### 5.5 掉线清理

两端收到 `EX_NETWORK_PINGOUT` 时都执行与 `handleDisConnectResult` 相同的清理：停 `barrierReadyTimer`、停隧道、清 `tunnelPeer`、`ShareCooperationServiceManager::stop()`、`targetDeviceInfo` 置为 `Connectable` 并 `updateDeviceState`、兼容模式下 `updateCooperationStatus(0)`、`targetDeviceInfo.reset()`。抽成私有方法 `resetSession()`，`disconnectToDevice`、`handleDisConnectResult`、PINGOUT、自动接受回滚共用。

被控端清理后 `receivingSessionActive` 为 false，主控端的重连请求不会再被 BUSY 拒绝。

## 6. 安全

- 自动接受是一条跳过人工确认的通道。约束：仅被控端本机点「总是接受」后生效；需要 IP + 证书指纹 + 方向同时匹配；可随时「忘记」。
- IP 不可信：`senderDeviceIp` 取自请求报文的 `req.host` 字段（`NetworkUtil` 处理 `APPLY_SHARE` 处），不是 socket 源地址，局域网内任何主机都可以填写。指纹在 `APPLY_SHARE` 中明文传输，同网段可被抓取。所以「IP + 指纹匹配」只能过滤误连，不能证明对方身份。
- 真正的信任来源是 barrier TLS：`writeTrustPrint` 写入受信指纹后，没有主控端证书私钥的一方无法完成握手，拿不到键鼠控制。
- 伪造请求的残余影响：被控端会执行一次自动接受（写历史、显示连接成功通知、短暂标记已连接）。由 5.2 的握手兜底在 30 秒内回滚，避免长期 BUSY 拒绝真正的主控端。若 session 层可取得对端真实地址，实现时改用真实地址比对 `ip`。
- 指纹只写入本地配置文件，不写入日志。
- 每次自动接受、自动接受回滚和自动发起都写日志，便于事后排查。

## 7. 改动范围

| 文件 | 改动 |
| --- | --- |
| `net/helper/autoconnector.{h,cpp}`（新增） | 状态机与定时器；通过接口注入「发起连接」「取消申请」动作和定时器，不直接调用 `ShareHelper::instance()`，便于单元测试 |
| `utils/rememberedconnection.{h,cpp}`（新增） | 记录读写与字段校验 |
| `net/helper/sharehelper.cpp` / `sharehelper_p.h` | 接入记住、自动接受与握手兜底、静默模式、事件转发；抽出 `resetSession()` 供断开/掉线/回滚共用 |
| `net/helper/dialogs/` 等待页 | 「记住此连接」勾选框 |
| `gui/widgets/deviceitem.cpp` | 「已记住」标签、「忘记此连接」按钮、自动连接状态文字 |
| `global_defines.h` 或同类常量文件 | 配置分组与键名常量 |
| `translations/*zh_CN*.ts` | 新增文案中文翻译 |

## 8. 测试

单元测试（`tests/` 下，只覆盖成功场景）：

- `RememberedConnection`：写入后读出字段一致；覆盖写入后只保留新记录
- 自动接受判定：IP、指纹、方向全部匹配时返回 true
- `AutoConnector`：`Waiting` 在定时器到点后调用连接；收到 `COMFIRM` 后转 `Connected`；`PINGOUT` 后回到 `Waiting`；`REFUSE` 后转 `Idle`；连续 `onVerifyTimeout` 时间隔按 30/60/120/300 秒递增

手工验证（tudou200 主控、tudou195 被控）：

1. 200 勾选「记住」连接 195，195 点「总是接受」，两边重启，确认自动协同
2. 断开 195 网线 30 秒后恢复，确认自动重连（验证 5.5 清理后两端都不再报「正在连接其他设备」/BUSY）
3. 195 关机，200 等待超过 1 分钟收到一次等待通知；195 开机后自动连上
4. 在 200 点「断开」，确认不再自动重连
5. 在 195 点「断开」，确认 200 不再自动重连
6. 195 点「忘记此连接」后重启 200，195 收到一次请求通知并点「拒绝」，确认 200 不再发起
7. 从 195 发起连接，200 点「总是接受」，重启两边，确认方向翻转

## 9. 构建与部署

- 在 `master` 上新建分支 `feat/remember-connection` 开发
- 本地用 `dpkg-buildpackage` 构建 deb，在 200、195 上同时替换系统包（两台从 1.2.7 一起升级，避免新旧协议混用）
- 系统更新可能覆盖此包，需要时重新安装

## 10. LightDM 登录界面键鼠协作

只支持 seat0 的 LightDM X11 登录界面（:0）和 IPv4 直连。登录认证仍由 LightDM 完成。登录界面不发布桌面发现信息。主控端单独跟踪待机服务的键鼠连接，不更改设备的桌面权限。收到握手事件时显示“正在自动连接…”，匹配已记住的客户端后显示“已连接”，暂停桌面重试并撤销等待提示。客户端离开、心跳超时或写入失败时清除连接状态并恢复重试。桌面连接成功后按桌面状态显示。

- 主控端记住被控端后，在等待桌面响应期间保留加密的 Barrier 服务，禁用待机剪贴板。桌面协商成功后恢复正常配置。
- 被控端需开启协作自启动、外设共享并记住主控端。管理员核对两端证书后，单独授权登录前控制。仅安装软件包不会授权。
- 授权文件为 root 所有的 `/etc/dde-cooperation-greeter.json`，权限 0600。字段 `user` 为本机登录账户，`ip` 和 `fingerprint` 必须与该账户的 RememberedConnection 匹配。指纹必须核对主控端实际证书的 SHA-256。更换证书后需重新核准。
- 服务降权到指定用户后读取桌面配置，使用 lightdm 身份运行客户端。临时凭据只存放于 systemd 的运行目录。登录界面客户端禁用剪贴板。用户会话启动前停止服务，另有 seat 状态检查。
- 部署前用 `lightdm --show-config` 核对现有 greeter-setup-script 和 session-setup-script。已有同名钩子时需由管理员合并。首次安装可在登录界面用 `systemctl start dde-cooperation-greeter.service` 启用，无需重启 LightDM。下次 LightDM 启动时加载钩子。
- 撤销时先删除授权文件，再执行 `systemctl stop dde-cooperation-greeter.service`。卸载前同样先撤销授权。
