# FCLink 协议 v1

本文是契约：设备端的 `fc_link` 和电脑端的 FCLink 都照这份文档实现。要改，先改这份文档。

> 改名说明（2026-12-20）：FCLink 原名 PicoLink。改名时协议里三个带名字的值跟着变了：发现探测串 `PICOLINK?` → `FCLINK?`（9 字节变 7 字节），屏幕帧的内容类型 `application/x-picolink-frame` → `application/x-fclink-frame`，帧头魔数 `PLF1` → `FCF1`；`/hello` 里的 `"os"` 从 `"PicoOS"` 变成 `"FangCunOS"`，OTA 校验的工程名从 `picoos` 变成 `fangcunos`。其余不变，`proto` 仍是 1。所以 PicoLink 0.3.0 及以前发现不了 FangCunOS 设备，FCLink 也发现不了 PicoOS 0.5.0 及以前的设备。

## 1. 传输

- **发现：** UDP 7881。
- **接口：** HTTP/1.1，TCP 7880。
  - 所有路径都以 `/api/v1/` 开头。
  - 文本一律是 UTF-8，JSON 一律是 `application/json; charset=utf-8`。
  - 每个响应都带 `Connection: close`（设备端连接数有限）。
- **认证：** 请求头 `Authorization: Bearer <token>`，`<token>` 是 32 位小写十六进制。只有 `/hello` 和 `/pair/*` 不需要认证。
- **错误：** 非 2xx 的响应体都是

```json
{"ok": false, "error": "<code>", "message": "<给人看的中文>"}
```

| HTTP | error | 何时出现 |
| --- | --- | --- |
| 400 | `bad_request` | 参数或请求体格式不对 |
| 401 | `unauthorized` | 没带令牌，或令牌无效 |
| 403 | `declined` | 用户在设备上点了取消，或配对码错误 |
| 404 | `not_found` | 资源不存在 |
| 409 | `busy` | 设备不在桌面（正在运行 APP），或另一个独占操作（OTA、APP 提交、配对）还没结束 |
| 409 | `locked` | 设备锁屏中，不接受远程输入或确认类操作 |
| 410 | `expired` | 配对或 OTA 会话已过期 |
| 413 | `too_large` | 请求体超过上限 |
| `wait` 不在 0–15000 范围内（`/screen`、`/logs`） | 400 `bad_request`，不悄悄截断 |
| OTA 上传的 `Content-Length` 不等于 begin 时给的 `size` | 400 `bad_request`，这次升级作废 |
| apply 时镜像还没校验通过 | 409 `busy` |
| 另一台电脑正在暂存同一个 `<dir>` | 409 `busy` |
| `/api/v1/` 下不存在的路径 | 404 `not_found`，不管带没带令牌 |
| 远程输入时，设备的输入队列 2 秒内都腾不出空位 | 409 `busy` |
| 422 | `invalid` | 内容校验失败（manifest、镜像、SHA-256） |
| 429 | `rate_limited` | 请求太频繁 |
| 500 | `internal` | 设备内部错误 |
| 503 | `no_card` | 没有卡，或卡没挂载 |

- **成功响应：** 2xx 的 JSON 一律带 `"ok": true`。

## 2. 发现（UDP 7881）

- 电脑每 2 秒向 `255.255.255.255:7881` 广播一次，内容是 7 字节的 ASCII `FCLINK?`。
- 设备收到后，单播回给发送方的 IP 和端口，内容是 `/hello` 的 JSON（不含 `ok` 字段）。
- 其他内容的报文一律忽略。
- 设备每秒最多回复 5 次。

## 3. 接口

### 3.1 `GET /api/v1/hello`（不需要认证）

```json
{"ok": true, "proto": 1, "os": "FangCunOS", "os_version": "0.4.0", "build": "101b0a30",
 "device_id": "a1b2c3d4e5f6", "name": "Pico-E5F6", "model": "RDP-G01-W",
 "port": 7880, "paired": false}
```

| 字段 | 说明 |
| --- | --- |
| `device_id` | Wi-Fi STA MAC 的 12 位小写十六进制 |
| `name` | `Pico-` 加 MAC 最后 4 位 |
| `os_version` | 固件镜像里的版本号（`esp_app_desc_t.version`，来自工程的 `PROJECT_VER`），和 OTA 镜像头里读到的是同一个值 |
| `build` | 固件 ELF 文件 SHA-256 的前 8 位（`esp_app_get_elf_sha256`）。它不是 bin 文件的哈希，电脑端只用它判断固件变没变 |
| `paired` | 请求带了有效令牌就是 true，否则 false |

### 3.2 配对

**`POST /api/v1/pair/request`**

- 请求体：`{"host": "<电脑名字，1–32 字符>"}`。
- 设备先检查状态：
  - 正在运行 APP，回 409 `busy`；
  - 锁屏中，回 409 `locked`；
  - 同时只能有一个配对，已有一个在进行中，回 409 `busy`。
- 检查通过后，设备显示 6 位码（`000000`–`999999`，随机），然后回：

```json
{"ok": true, "pair_id": "<16 位十六进制>", "expires_in": 120}
```

**`POST /api/v1/pair/confirm`**

- 请求体：`{"pair_id": "…", "code": "123456"}`。
- 配对码正确时，回：

```json
{"ok": true, "token": "<32 位十六进制>"}
```

- 设备关掉弹窗，记下这台电脑。
- 已存满 4 台时，挤掉最久没用的那台。
- 配对码错误回 403 `declined`；同一个 `pair_id` 错满 3 次就作废，之后回 410 `expired`。
- 在设备上点“取消”，或者超时，都回 410 `expired`。

**`DELETE /api/v1/pair`**（需要认证）

- 删除当前令牌对应的这台电脑，回 `{"ok": true}`。

**限速**

- `pair/request` 每分钟最多 5 次，超出回 429。因为忙或锁屏被拒的请求也算在这 5 次里。

### 3.3 `GET /api/v1/info`

```json
{"ok": true,
 "os_version": "0.4.0", "build": "101b0a30", "api": "0.3", "idf": "v6.1",
 "partition": "ota_0", "ota_slots": 2, "uptime_s": 1234, "reset_reason": "poweron",
 "rolled_back": false,
 "mem": {"internal_free": 150000, "internal_min": 19000, "psram_free": 7000000, "psram_min": 6800000},
 "battery": {"valid": true, "percent": 82, "charging": false, "full": false},
 "card": {"present": true, "mounted": true, "total": 31914983424, "free": 30000000000, "apps_bytes": 123456},
 "net": {"ssid": "home", "rssi": -52, "ip": "192.168.1.23"},
 "time": {"valid": true, "local_unix": 1766100000},
 "screen": {"w": 684, "h": 1216, "locked": false, "app": "com.fangcun.sketch"},
 "settings": {"sound": 1, "key_click": 0, "lock_sec": 300, "link": 1}}
```

- 设备上取不到的字段，填 `null`，不要省略。
- `screen.app` 没有 APP 在运行时填 `null`。
- `time.local_unix` 是本地墙上时间（已经加上 UTC+8）从 1970 年起的秒数，电脑端按 UTC 格式化就是设备上显示的时间。`valid` 为 false 时，它填 `null`。

### 3.4 画面

**`GET /api/v1/screen?after=<frame_id>&wait=<ms>`**

- `after` 默认 0，`wait` 取 0–15000，默认 0。
- 当前帧号大于 `after`，立即回当前帧。
- 否则最多等 `wait` 毫秒：等到新帧就回新帧；等不到回 204，没有响应体。
- 成功时 `Content-Type: application/x-fclink-frame`，响应体格式如下（小端）：

| 偏移 | 类型 | 内容 |
| --- | --- | --- |
| 0 | char[4] | `FCF1` |
| 4 | u16 | 宽度 w（逻辑方向，684） |
| 6 | u16 | 高度 h（1216） |
| 8 | u32 | frame_id |
| 12 | u8 | 编码：1 = RLE4 |
| 13 | u8 | 标志：bit0 锁屏中，bit1 有 APP 在运行 |
| 14 | u16 | 保留，0 |
| 16 | … | RLE4 数据 |

**RLE4 编码**

- 像素按行主序排列，总数是 w×h，灰度 0（黑）到 15（白）。
- 数据是一串记录：`[u8 gray][LEB128 run]`。
  - `gray` 必须不超过 15；
  - `run` 至少是 1；
  - 所有 `run` 之和正好等于 w×h，并且记录之间不跨帧。
- 解码器遇到以下任一情况就报错并丢弃这一帧：
  - 和不对；
  - `gray` 大于 15；
  - `run` 为 0；
  - LEB128 超过 5 字节。
- 编码时不要求相邻记录灰度不同，但设备端应当合并相邻的同色记录。

### 3.5 远程输入

**`POST /api/v1/input`**

请求体是下面两种之一：

```json
{"kind": "key", "key": "left|middle|right", "long": false}
{"kind": "tap", "x": 100, "y": 200}
```

- 坐标是逻辑坐标，范围 0..w-1 和 0..h-1；越界回 400。
- 锁屏中回 409 `locked`（解锁必须按真实的按键）。
- 成功回 `{"ok": true}`。

### 3.6 APP

**`GET /api/v1/apps`**

```json
{"ok": true, "running": "com.fangcun.sketch",
 "apps": [{"dir": "com.fangcun.sketch", "id": "com.fangcun.sketch", "name": "画板", "version": "1.0.0",
           "runnable": true, "reason": "", "has_icon": true, "bytes": 52344}]}
```

- 没有卡时回 503 `no_card`。
- 扫描规则要求 manifest 里的 `id` 等于目录名，所以 `dir` 和 `id` 总是相同（2026-12-19 定）。

**`GET /api/v1/apps/<dir>/icon`**

- 回原始的 4608 字节（96×96 g4），`application/octet-stream`；没有图标回 404。

**`PUT /api/v1/apps/<dir>/stage/<path>`**

- 响应体以外的规则：
  - 请求体是文件原始内容，单个文件上限 4 MB（超过回 413）；
  - 写到 `.staging/<dir>/<path>`，需要的子目录自动建；
  - 同一个 `<dir>` 同时只能有一个暂存会话；暂存 10 分钟没有活动，就清掉。
- 成功回 `{"ok": true, "bytes": n}`。

**`POST /api/v1/apps/<dir>/commit`**

- 什么都没暂存过，回 404。
- 先校验 `manifest.json`：用 `fc_apps_validate_dir`，规则和开机扫描相同。
  - manifest 缺失、解析不了、字段不对、`id` 和目录名不一致：回 422，`message` 是原因，正式目录不动。
  - manifest 合法但这版固件跑不了（比如要求更高的 API）：照样换入，回 200，`runnable` 为 false，`reason` 写原因。
- 然后换入正式目录，再重新扫描。成功回：

```json
{"ok": true, "runnable": true, "reason": ""}
```

**`DELETE /api/v1/apps/<dir>/stage`**

- 丢弃暂存内容，回 `{"ok": true}`。

**`DELETE /api/v1/apps/<dir>`**

- 删除这个 APP。
- 它正在运行回 409 `busy`，不存在回 404。

**名字规则**

- `<dir>` 就是 APP 的 id，规则也和 id 相同：匹配 `[a-z0-9._-]{3,64}`，不能以 `.` 开头，也不能含有 `..`。例如 `com.fangcun.sketch`。（2026-12-20 改：卡上现有的 APP id 都带点。）
- `<path>` 按 `/` 分段：每段匹配 `[A-Za-z0-9._-]{1,48}`，不能是 `.` 或 `..`，最多 4 段。
- 不合规回 400。

### 3.6.1 M5 新增（固件 0.5.0 起；旧固件返回 404）

规则见 [M5 实施规格](M5_实施规格.md) §6.2。

| 请求 | 成功 | 失败 |
| :--- | :--- | :--- |
| `POST /api/v1/apps/<dir>/launch` | 200 `{"ok":true}`，返回时应用已在运行 | 404 `not_found`；409 `locked`；409 `busy`；422，`message` 里是原因 |
| `POST /api/v1/apps/stop` | 200 `{"ok":true,"stopped":true}`；没有应用在运行时 `stopped` 为 false | 409 `locked`；409 `busy` |
| `POST /api/v1/apps/<dir>/enable` | 200 `{"ok":true}` | 404 `not_found` |
| `DELETE /api/v1/apps/<dir>?data=1` | 和卸载一样，另外删除这个应用的数据目录 | 和卸载一样 |

`GET /api/v1/apps`：每个应用多 `"disabled"`（布尔）、`"crashes"`（整数）、`"has_data"`（布尔）。顶层的 `"running"`（正在运行的应用目录名，或 `null`）在 0.4.0 里已经有，没有变化。

### 3.7 日志

**`GET /api/v1/logs?after=<seq>&wait=<ms>`**

- `wait` 取 0–15000。

```json
{"ok": true, "next": 1234, "dropped": 0,
 "lines": [{"seq": 1200, "ms": 51234, "level": "I", "tag": "fc_net", "text": "connected ok try=1"}]}
```

| 字段 | 说明 |
| --- | --- |
| `seq` | 单调递增 |
| `level` | E、W、I、D、V 之一，取不到时填 `?` |
| `dropped` | 请求的 `after` 太旧，已经被环形缓冲覆盖掉的行数 |
| `next` | 下次请求时传给 `after` 的值 |

- 每次最多回 200 行。
- 没有新行，就等 `wait` 毫秒；还是没有，回空的 `lines`。

**`GET /api/v1/logs/events`**

- 回卡上的 `events.log` 原文，`text/plain`。
- 加 `?old=1` 时，回轮换下来的旧文件。

### 3.8 固件升级（OTA）

1. **`POST /api/v1/ota/begin`**

   请求体：

   ```json
   {"size": 2262768, "sha256": "<64 位十六进制>", "version": "0.4.0"}
   ```

   - 先检查（检查的先后顺序如下）：
     - 锁屏中，回 409 `locked`；
     - 正在运行 APP，或已有升级在进行，回 409 `busy`；
     - 镜像超过 3 MB，回 413；
     - 电量低于 30% 且没在充电，回 422，`message` 是“电量不足 30%，请先充电”。
   - 检查通过后，设备弹出确认框，这个请求会一直挂着，最多 60 秒。
   - 用户按“升级”，回：

     ```json
     {"ok": true, "ota_id": "<16 位十六进制>"}
     ```

   - 用户按“取消”回 403 `declined`；超时回 410 `expired`。
2. **`PUT /api/v1/ota/<ota_id>`**
   - 请求体是完整的镜像，`Content-Length` 必须等于 `size`。
   - 设备边收边写。写完后依次校验：SHA-256、镜像本身、`project_name == "fangcunos"`（PicoOS 0.5.0 及以前要求的是 `"picoos"`，所以从 PicoOS 升到 FangCunOS 不能走 OTA，第一次要用 USB 烧录）。
   - 通过回 `{"ok": true}`；校验失败回 422，这次升级随之作废。
   - 中途断开，这次升级也作废。
3. **`POST /api/v1/ota/<ota_id>/apply`**
   - 回 `{"ok": true}`，设备 1 秒后重启。
4. **`DELETE /api/v1/ota/<ota_id>`**
   - 放弃这次升级（只在 apply 之前有效）。
5. **超时**
   - 升级会话 5 分钟内没有活动，就自动作废。

### 3.9 其他

**`POST /api/v1/reboot`**

- 正在升级时回 409。
- 否则回 `{"ok": true}`，设备 1 秒后重启。

## 4. 边界情况（2026-12-19 定）

| 情况 | 处理 |
| --- | --- |
| `/screen` 的 `after` 大于设备当前帧号（设备重启过） | 立刻回当前帧，不等待 |
| `/logs` 的 `after` 大于设备最新序号 | 按 0 处理，从头开始给 |
| 未知的 `pair_id` | 410 `expired` |
| 未知的 `ota_id` | 404；刚结束的那一个回 410 |
| 设备的 4 个工作线程都在忙 | 409 `busy`，电脑端稍后重试 |
| 配对时的电脑名 | 只保留可打印的 ASCII，其他字符变成 `?` |
| 上传 | 必须带 `Content-Length`，不支持 chunked |
| 请求体超过上限 | 设备回 413 后可能直接关闭连接，电脑端也要把“连接被重置”当作 413 处理 |

## 5. 版本

- 本协议的版本号是 `proto: 1`。
- 电脑端遇到 `proto` 大于 1 的设备，提示“请更新 FCLink”，不连接。
