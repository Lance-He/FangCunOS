# FCLink

FangCunOS 设备的电脑端管理软件（M4 起，当前 0.4.0）。原名 PicoLink，2026-12-20 随系统改名（PicoOS → FangCunOS），0.3.0 及以前的版本叫 PicoLink。功能：在局域网里发现设备、配对、画面镜像和远程操作、读取信息、安装和卸载 APP、远程启动和停止 APP（M5）、实时日志、固件升级（OTA）、空闲自动断开（M5）。

FCLink 只连真实设备，没有模拟设备，也没有演示或离线预览模式。

- 协议契约：[`docs/03_design/M4_FCLink_协议.md`](../docs/03_design/M4_FCLink_协议.md)
- 设计：[`docs/03_design/M4_FCLink_设计.md`](../docs/03_design/M4_FCLink_设计.md)

技术栈：Tauri 2（Rust 后端）+ React + TypeScript + Vite。

## 从 PicoLink 换到 FCLink

- **只连 FangCunOS 0.6.0 及以后的设备。** 发现探测串从 `PICOLINK?` 改成了 `FCLINK?`，还在跑 PicoOS 0.5.0 及以前固件的设备不会出现在列表里；反过来，旧的 PicoLink 也找不到新固件。设备先用 USB 烧上 FangCunOS（见 `../fangcunos/README.md`），再用 FCLink 连。
- **不用重新配对。** 应用标识从 `com.picoos.picolink` 改成 `com.fangcun.fclink`，配置目录跟着从 `%APPDATA%\com.picoos.picolink` 变成 `%APPDATA%\com.fangcun.fclink`。第一次启动时，新目录里没有 `tokens.json` 而旧目录里有，就把旧的复制过来，旧文件不删。设备那边的配对记录也会随固件的开机迁移保留下来。
- **界面偏好要重设一次。** 界面缩放、空闲自动断开这些存在 WebView 的 localStorage 里，键名和数据目录都变了，不迁移。
- **固件页只认 `fangcunos.bin`。** 镜像头里的工程名必须是 `fangcunos`，选到旧的 `picoos.bin` 会被拒绝。
- 可执行文件是 `fclink.exe`。旧的 PicoLink 如果是用安装包装的，要自己卸载；旧的桌面快捷方式可以删掉，用 `tools/make_shortcut.ps1` 重建。

## 应用页（M5，固件 0.5.0 起）

- 每个 APP 一行：图标、名字、版本、目录名、大小。正在运行的那行有“运行中”标签，按钮是“停止”；其他行是“启动”（会先关掉正在运行的 APP）。列表标题旁也有一个“停止”。
- 连续出错被设备停用的 APP 有“已停用”标签和说明，“启动”不可用，旁边多一个“重新启用”（崩溃计数归零，不会立刻启动）。出过错但没停用的显示“出错 N 次”。
- 卸载时，如果这个 APP 在卡上有数据（存档、设置），确认框里多一个“同时删除它的数据”的勾选框，默认不勾。正在运行的 APP 不能卸载，先停止。
- 旧固件（0.4.x）：列表里没有 `disabled` 等新字段，启动、停止、重新启用都不可用，列表上方有一行虚线框提示“设备固件太旧”；安装和卸载照常。注意顶层 `running` 旧固件也有，不能用它判断。
- 列表每 5 秒自动刷新一次（操作进行中不刷），所以在设备上打开或退出 APP，电脑上很快能看到。

截图：`docs/screenshots/11_应用页.png`（运行中）、`11b_应用页_已停用.png`（已停用、出错次数）、`12_卸载确认_删数据.png`、`13_应用页_旧固件.png`（真机 0.4.0，只读）。11、11b、12 是开发时对着一个临时的本机假设备截的（还没有 0.5.0 的真机），假设备不在项目里，FCLink 本身仍然只连真实设备。

## 空闲自动断开（M5.7）

- 设置页“空闲自动断开”：关闭、5、10（默认）、30、60 分钟，存在本机（WebView 的 localStorage，和界面偏好放在一起）。
- 连着设备时，FCLink 窗口里的鼠标移动、点击、滚轮、键盘都算操作，会让计时从头开始；设备画面自己在变不算。
- 固件升级、APP 安装或卸载进行中不计时，做完从头开始（`beginBusy()`，在 finally 里结束，切到别的页也不会漏）。
- 最后 30 秒状态行整行反色提示“空闲 N 分钟，M 秒后自动断开 · 动一下鼠标就取消”。
- 到时间：关掉开着的对话框，断开，回到设备列表，顶部提示“空闲超过 N 分钟，已自动断开”。不自动重连，令牌保留，再点“连接”就行。
- 计时逻辑在 `src/session/idle.ts`（纯逻辑），测试在 `tests/idle.test.ts`（`npm test`）；界面接线在 `src/hooks/useIdleDisconnect.ts`。

截图：`docs/screenshots/14_设置_空闲断开.png`、`15_空闲断开提醒.png`、`16_空闲已断开.png`（对着本机假设备，设成 5 分钟真的等到断开）。11–16 用 WebView 自己的截图接口（CDP `Page.captureScreenshot`）截，不受别的窗口遮挡，所以窗口外是白底，不是透明。

## 怎么连上设备

1. 设备开机，在 **设置 → 电脑连接** 里打开。这个页面会显示设备的 IP。
2. 电脑和设备连**同一个 Wi-Fi**（同一网段，路由器没有开“AP 隔离”）。
3. 打开 FCLink。设备一般在几秒内出现在列表里（每 2 秒广播一次，UDP 7881）。如果没出现，比如广播被路由器挡了，就点“手动添加”，输入设备上显示的 IP（可以写成 `ip:端口`，端口默认 7880）。
4. **第一次连接要配对**：点“连接”后，设备屏幕上会出现 6 位配对码，把它输入 FCLink。配对前设备要解锁，并且停在桌面（不在运行 APP）。配对成功后，令牌存在本机的配置目录（`app_config_dir()/tokens.json`，Windows 上是 `%APPDATA%\com.fangcun.fclink\tokens.json`），以后连接不用再配对。设备上取消配对或令牌失效后，FCLink 会回到配对页。
5. 连上后：左边白色 Pico 机身的屏幕区是画面镜像（点画面等于点屏幕；下巴上是左/中/右三个键，按住超过 0.8 秒算长按），右边纸片面板的竖排图标栏切换“概览 / 应用 / 日志 / 固件 / 设置”。

连接状态：面板页眉左边显示“● 设备名 已连接”、闪烁的“正在重连…”或“× 未连接”，机身顶上的小灯同步；面板底部状态行显示帧号、延迟、IP 和系统版本。

- 画面用 `wait=15000` 长轮询，设备一出新帧就显示。
- 后台每 3 秒发一次 hello 做心跳，连续 2 次失败就判为断开，并立刻打断还在等的长轮询。
- 断开后每 2 秒重连一次，设备换了 IP 时也会用广播发现的新地址。
- 重连成功后自动恢复画面和日志。如果连上的是另一台设备（device_id 不同）、协议版本更新，或令牌已失效，会停下来并说明原因。

## 目录

```
fclink/
├── tests/
│   └── e2e_device.py       真机端到端脚本（只用 Python 标准库）
├── tools/
│   ├── winpath.sh          Git Bash 下去掉 /usr/bin 的 PATH 小工具（见“Windows 构建环境”）
│   ├── prepare_gnu.py      windows-gnu 打包前复制 WebView2Loader.dll
│   ├── make_icon.py        生成应用图标的源 PNG
│   ├── subset_font.py      像素字体子集化（见“界面风格”）
│   └── ui_shots.py         开发用：启动 release 版截图，检查灰阶、异形窗口对齐、点击穿透
├── docs/screenshots/       ui_shots.py 生成的界面截图
├── public/licenses/fonts/  字体许可证（打包进 dist/licenses）
├── src/                    界面
│   ├── assets/fonts/       子集化后的像素字体（woff）
│   ├── styles/theme.css    5 个灰阶、字号、间距、网点图案和通用控件（重新设计时改这里）
│   ├── styles/fonts.css    @font-face
│   ├── styles/app.css      布局，只引用 theme.css 的变量
│   ├── device/pico_shape.ts  异形窗口的形状参数（机身、屏幕、按键、面板）：画图和窗口区域共用这一份
│   ├── api/                与后端通信（invoke / 事件 / 文件对话框）和类型
│   ├── hooks/              数据逻辑（设备列表、配对、画面、信息、应用、日志、固件）
│   └── components/         展示组件（机身实物图、待机画面、面板页眉、状态行、设备列表、配对页、四个页面、设置）
│       └── ui/             像素图标、分段进度条、横幅、确认框、反色闪、界面设置、整数缩放
└── src-tauri/
    ├── core/               fclink-core：协议解析、HTTP 客户端、发现、令牌、APP 包、固件（不依赖 Tauri）
    │   └── src/proto/      leb128 / frame（FCF1 + RLE4）/ discovery / image / names
    ├── src/lib.rs          Tauri 命令、会话（画面/日志长轮询、心跳、断线重连）、OTA 流程
    └── src/window_shape.rs 异形窗口：按前端给的矩形设置窗口区域（Windows 用 SetWindowRgn）
```

数据流：`hooks` 调 `api/fclink.ts` → Tauri 命令（`src-tauri/src/lib.rs`）→ `fclink-core` 的 `DeviceClient` → 设备 HTTP 7880。画面和日志由后端长轮询，解码后用事件（`frame`、`logs`）推给界面。画面是每像素 1 字节灰度（0..15）的 base64。

客户端遵守协议 §4 的边界规定：

- 设备回 409 `busy` 时，GET 请求稍后自动重试（0.3 / 0.7 / 1.5 秒）。
- 上传时连接被设备重置，按 413 处理。
- 上传都带 `Content-Length`。
- 配对时的电脑名只保留可打印 ASCII，其他字符变成 `?`。
- 日志的 `next` 比请求的 `after` 小，说明设备重启过，就从头接上，并在日志里插一条分隔线。
- 远程输入回 409 `busy`（设备的输入队列满）时，0.3 秒后重试一次。
- APP 的目录名就是 id：小写字母、数字、`. _ -`，3–64 个字符，不能以 `.` 开头，不能含 `..`（例如 `com.fangcun.sketch`）。
- 提交 APP 后如果 `runnable=false`，界面用警告样式显示设备给的原因，APP 列表里也会标“不能运行”。
- 固件页的版本以镜像头（`esp_app_desc.version`）为准。升级成功的判断是：build 变了，并且设备报的 `os_version` 等于镜像里的 version。
- 设备时间 `time.local_unix` 已经加了 UTC+8，界面按 UTC 格式化；`valid=false` 时显示“未校时”。

## 界面风格（像素墨水屏）

设计规范：[`docs/03_design/FCLink_UI_墨水屏风格.md`](../docs/03_design/FCLink_UI_墨水屏风格.md)。要点：

- 只用 5 个灰阶（`theme.css` 里的 `--paper` `--paper-2` `--ink` `--ink-2` `--ink-3`），没有彩色、渐变、模糊、圆角。状态靠形状和文字（实心/空心方块、斜线、网点）。
- 异形窗口（规格 §7）：左边是白色 Pico 机身的矢量实物图（屏幕区 342×608 = 684×1216 的 ½，下巴上三个凸起的胶囊键），右边是从机身里抽出来的纸片面板；其余透明，点击穿透到后面的程序。窗口固定 906×688 设计像素，不能最大化。
- 面板：32 像素页眉（连接状态 + 最小化、置顶、关闭，可拖动），左侧 48 像素竖排图标栏，内容区约 432×520 可滚动，底部 24 像素状态行。按住机身外壳或页眉都能拖动窗口。
- 没连接时屏幕区是像素画待机画面，配对时提示“请看真机屏幕上的配对码”；锁屏、断线遮罩画在屏幕区里。
- 图标是 16×16 位图（`components/ui/Icon.tsx`），只按整数倍放大。网点是 2×2 / 4×4 的 PNG 小图，`image-rendering: pixelated`。
- 动画都用 `steps()`；进度条按格跳。

### 字体

- 来源：[Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font) 2026.11.10，12px 的 `zh_hans` 比例版和等宽版。许可证 SIL OFL 1.1；它合并了 Ark Pixel、Cubic 11、Galmuri 的字形，这几个的许可证（也都是 OFL）一起放在 `public/licenses/fonts/`，构建时复制到 `dist/licenses/`，随程序发布。
- 子集化：`tools/subset_font.py`（需要 fonttools），收 ASCII、常用符号、本项目和 fangcunos 源码里出现的所有字、GB2312 一级字，共 3915 个字符。输出 `src/assets/fonts/FCPixel.woff`（约 197 KB）和 `FCPixelMono.woff`（约 197 KB）。改了界面文字、出现新字时重新跑：

```powershell
py -3.10 -I tools/subset_font.py <fusion-pixel-12px-proportional-zh_hans.ttf> <fusion-pixel-12px-monospaced-zh_hans.ttf>
```

- 字号只用 12 的倍数（12/24/36/48），关掉字体平滑。WebView2 加了 `--disable-lcd-text`，去掉 ClearType 的彩边。

### 异形窗口怎么做的

- 形状只定义一次：`src/device/pico_shape.ts`。机身、面板都是“阶梯圆角矩形”（每级 4 px），可以精确拆成一组矩形。机身比例按真机 117.5×66.2 mm 和屏幕 297 PPI 换算（见文件里的注释），以后有真机照片或尺寸只改这个文件。
- 前端用它画 SVG（`components/PicoBody.tsx`，`shape-rendering: crispEdges`），同时把矩形列表乘以界面倍数 n 交给 Rust 命令 `set_window_shape`（`src-tauri/src/window_shape.rs`）。
- Windows 下用 `SetWindowRgn` 设窗口区域。选它而不是“轮询光标 + `set_ignore_cursor_events`”的原因：区域外的部分不属于这个窗口，系统做命中测试时直接落到后面的程序，不用轮询、没有延迟、没有漏点；阶梯边角本来就是矩形拼的，区域和画出来的边逐像素对齐；区域外也不绘制，所以不需要 WebView 真透明也不会露底。Windows 专用代码在 `#[cfg(windows)]` 里，其他平台暂时不设区域（macOS 以后补）。
- 窗口配置：`decorations: false`、`transparent: true`、`shadow: false`、`resizable: false`、`maximizable: false`。投影是形状里画的 4 px 墨黑硬投影，也算在窗口区域里。

### 高 DPI

浏览器在 125%/150% 下把 1 个 CSS 像素画成 1.25/1.5 个物理像素，像素图会糊，异形窗口的边也会错位。做法（`components/ui/scale.ts`）：

1. 读系统缩放 s（`scaleFactor()`），选整数倍 n = round(s)；这块显示器的工作区放不下 906×688 × n 时退到 floor(s)，至少 1。
2. 用 `webview.setZoom(n / s)`，让页面的 `devicePixelRatio` 正好等于 n，1 个设计像素 = n 个物理像素。窗口大小设成 906n×688n 物理像素，窗口区域 = 形状矩形 × n，所以边角在任何倍数下都对齐。
3. 设置页里可以固定 1×/2×/3×；放不下的档位是灰的。
4. 屏幕区 342×608 设计像素：n = 1 时镜像正好 ½（浏览器平滑缩放，2×2 求平均，细线不丢），n = 2 时正好 1:1。

所以 150% 的屏上界面按 2× 画（放得下时），100%/125% 按 1×。这需要权限 `core:webview:allow-set-webview-zoom`。

### 界面截图工具

`tools/ui_shots.py` 启动 release 版 `fclink.exe`（带 WebView2 调试端口），自动点界面并截屏到 `docs/screenshots/`。截的是屏幕上真实的像素，窗口区域以外设成透明（PNG 带 alpha）。它还检查：

- 像素字体已加载，`devicePixelRatio` 是整数，窗口大小 = 906×688 × n；
- 窗口区域最外一圈像素 100% 是墨黑描边（画出来的边和窗口的边对齐），1× 和 2× 各查一次；
- 点击穿透：在 FCLink 后面放一个记录点击的窗口，点透明处和圆角外的缺口，应该是后面的窗口收到；点形状里面则收不到；
- 拖机身和页眉移动窗口、双击页眉不最大化、置顶、最小化后区域还在、关闭。

会移动鼠标，运行时别碰电脑。

```powershell
python tools/ui_shots.py
```

加 `--pair-page` 会临时把令牌文件挪开去截配对页（局域网里要有在线设备，只截图不配对），截完原样放回；`--no-window` 不做鼠标检查。

## 开发

先装依赖：

```powershell
npm install
```

开发模式（Vite 热更新 + Tauri 窗口）：

```powershell
npm run tauri dev
```

只跑界面构建（类型检查 + 打包前端）：

```powershell
npm run build
```

Rust 单元测试（在 `src-tauri` 下）：

```powershell
cargo test
```

### Windows 构建环境（重要）

Tauri 在 Windows 上默认用 MSVC 工具链，需要 **Visual Studio 2022 生成工具的“使用 C++ 的桌面开发”**（含 Windows SDK）。装好以后，上面的命令可以直接用。

**正式发布用 MSVC**（`stable-x86_64-pc-windows-msvc`，也是 rustup 的默认工具链）。这台开发机虽然装了 Rust 的 MSVC 工具链，但没有 MSVC 的链接器和库（2026-12-20 查过）：

- `C:\Program Files\Microsoft Visual Studio\2022` 和 `D:\Microsoft Visual Studio\2022` 都是空目录。
- `vswhere -all -prerelease` 找不到任何 Visual Studio 实例。
- `C:\Program Files (x86)\Windows Kits\10` 下只有 `UnionMetadata`，没有 `Lib`（注册表里留着 10.0.22000 / 10.0.26100 的登记，但文件不在）。
- 所以 `cargo build` 在 MSVC 下报 `linker link.exe not found`。

用 Visual Studio Installer 装上“使用 C++ 的桌面开发”（含 MSVC v143 和 Windows 11 SDK）以后，不用改任何配置，直接运行 `cargo test` 和 `npm run tauri build` 就是 MSVC 构建。在那之前，本期是用已装好的 **`1.88.0-x86_64-pc-windows-gnu`** 工具链构建和测试的。在 PowerShell 里先设：

```powershell
$env:RUSTUP_TOOLCHAIN = "1.88.0-x86_64-pc-windows-gnu"
```

然后再执行 `cargo test`、`npm run tauri:dev:gnu`、`npm run tauri:build:gnu`。

在 Git Bash 里还要注意：`/usr/bin/link` 会盖住 MSVC 的 `link.exe`，`npm` 也要写成 `npm.cmd`。可以这样：

```bash
source tools/winpath.sh            # 提供 wcargo / wnpm，调用时去掉 Git 的 /usr/bin
export RUSTUP_TOOLCHAIN=1.88.0-x86_64-pc-windows-gnu
cd src-tauri && wcargo test
```

其他说明：

- 本机 Rust 是 1.88，而最新的 Tauri 2.13 要求 1.92。`src-tauri/.cargo/config.toml` 打开了按 `rust-version` 选依赖（`incompatible-rust-versions = "fallback"`），所以锁定在 Tauri 2.11.x。npm 端相应锁在 `@tauri-apps/api ~2.11`、`@tauri-apps/plugin-dialog ~2.7`、`@tauri-apps/cli ~2.11`。以后升级 Rust 后可以一起放开。
- 库只编成 `rlib`，不编 `cdylib`/`staticlib`：windows-gnu 上 `cdylib` 会超出导出序号上限，桌面端也用不到。
- Rust 的单元测试都在 `fclink-core` 里，不链接 WebView2；`fclink` 这个包本身设了 `test = false`。这样跑测试不需要图形环境，也不会被 PATH 里别的程序带的旧 `WebView2Loader.dll` 影响。

## 真机端到端测试

`tests/e2e_device.py` 对着一台真实设备把协议接口跑一遍，只用 Python 标准库。

```powershell
python tests/e2e_device.py
```

```powershell
python tests/e2e_device.py --host 192.168.1.23
```

| 参数 | 作用 |
| --- | --- |
| （不写） | 广播自动发现。局域网里只有一台时直接用；有多台会列出来，要你用 `--device-id` 或 `--host` 选 |
| `--host ip[:port]` | 直接指定设备 |
| `--device-id <12位>` | 有多台时选哪一台 |
| `--broadcast 192.168.1.255` | 广播被挡时换成子网广播地址 |
| `--repair` | 忽略保存的令牌，重新配对 |
| `--ota <fangcunos.bin>` | 同时测固件升级（见下） |
| `--unpair` | 跑完取消这次的配对 |

默认只做只读和可撤销的步骤：

1. **发现和 hello**：检查字段、device_id、name、build 格式。
2. **认证**：不带令牌或令牌错误回 401；未知 pair_id 回 410。
3. **配对**：要人看着设备屏幕，把配对码输入终端。令牌存进 `tests/.e2e_token.json`（已加入 `.gitignore`），下次直接用。
4. **info**：检查全部字段，打印版本、分区、电量、IP。
5. **画面**：拉一帧，用脚本里独立写的 FCF1/RLE4 解码器校验（和 Rust 端交叉核对）；检查 `after` 很大时立刻回帧、`wait` 越界回 400。
6. **远程输入**：先发两条会被拒的请求（越界点击、未知按键，都应回 400，不会产生操作）。然后按一次中键回桌面，测新帧多久到达（要求 ≤ 2 秒）。设备锁屏时会先请你手动解锁。
7. **日志**：拉取、长轮询、`after` 很大时按 0 处理、事件日志。
8. **APP**：
   - 列表、dir 等于 id、取一个图标。
   - 非法目录名（大写、以点开头、含 `..`、太短）回 400；超过 4 MB 的上传回 413，或连接被重置。
   - 没暂存就提交回 404；manifest 的 id 和目录名不一致回 422。
   - 装一个测试 APP `com.fangcun.fclink-e2e`：manifest 合法，但要求 API 99.0，也没有程序文件，所以提交应回 200、`runnable=false` 并带原因，不会被误启动。确认它在列表里，再卸载掉。
   - 卡上原来就有 `com.fangcun.fclink-e2e` 时跳过安装，不覆盖。
9. **OTA 只读检查**：未知 ota_id 回 404，缺字段回 400；未知路径不管带没带令牌都回 404。

**固件升级只有加 `--ota <bin>` 才跑：**

1. 脚本先解析镜像，打印 version、project_name、SHA-256，以及升级后应有的 build。
2. 在终端输入 `yes` 确认。
3. 60 秒内在设备上按“升级”。
4. 上传前先试一次 apply，应回 409（还没校验）。然后上传镜像并 apply，等设备重启回来，检查 build 变了、`os_version` 等于镜像头里的 version，并检查令牌还有效。

升级前设备要醒着、电量 ≥ 30% 或在充电、停在桌面。

找不到设备时，脚本打印“未找到设备”和排查建议，退出码 2。

最后会汇总：通过 / 失败 / 跳过 / 需要人看（比如按中键后这一页没有刷屏）。全部通过时退出码 0，有失败时退出码 1。

## 打包

有 MSVC 工具链的电脑：

```powershell
npm run tauri build
```

这台电脑（windows-gnu 工具链，先设好 `RUSTUP_TOOLCHAIN`，见上文）：

```powershell
npm run tauri:build:gnu
```

`tauri:build:gnu` 先运行 `tools/prepare_gnu.py`，把锁定版本的 `webview2-com-sys` 自带的 `WebView2Loader.dll` 复制到 `src-tauri/gnu-runtime/`，再用 `src-tauri/tauri.gnu.conf.json` 把它作为资源打进安装包。原因：windows-gnu 下 `fclink.exe` 动态链接 `WebView2Loader.dll`，两者必须放在同一目录；MSVC 下是静态链接，不需要这一步。开发时用 `npm run tauri:dev:gnu`，道理相同。

产物：

- `src-tauri/target/release/fclink.exe`（要和同目录的 `WebView2Loader.dll` 一起用）
- `src-tauri/target/release/bundle/nsis/FCLink_<版本>_x64-setup.exe`（NSIS 安装包；第一次打包时 Tauri 会自动下载 NSIS）

目标电脑需要 WebView2 运行时（Windows 10/11 一般自带）。

## 测试一览

| 命令 | 内容 | 要不要设备 |
| --- | --- | --- |
| `cargo test`（在 `src-tauri`） | 协议单元测试，全部用固定字节：LEB128、FCF1/RLE4 的全部错误情况、发现报文、镜像头（含真实 `fangcunos.bin`，不存在就跳过）、名字规则和配对电脑名、APP 包、令牌文件、设备列表的过期清理；M5 的启动、停止、重新启用、带数据卸载的请求路径和错误说明（本地假 TCP 服务，只在测试里） | 不要 |
| `npm run build` | TypeScript 类型检查 + 前端打包 | 不要 |
| `npm test` | 空闲自动断开的计时逻辑：到时断开、操作后重置、忙碌时暂停、关闭时不断开、提醒、全局忙计数（node 自带测试框架，不装别的包） | 不要 |
| `python tools/ui_shots.py` | 界面截图、灰阶、异形窗口对齐和点击穿透检查（先 `npm run tauri:build:gnu`） | 不要（`--pair-page` 要） |
| `python tests/e2e_device.py` | 真机端到端，见上文 | 要 |

## macOS 以后要注意

- 异形窗口的点击穿透目前只有 Windows 实现（`src-tauri/src/window_shape.rs` 的 `#[cfg(windows)]`）。Mac 上要补：透明窗口 + 按 `pico_shape.ts` 的矩形判断光标位置，切换 `set_ignore_cursor_events`，或者用 NSWindow 的形状遮罩。
- 除此之外，代码里没有 Windows 专用的东西：
  - 路径都来自 Tauri 的路径 API，令牌在 `app_config_dir()/tokens.json`。
  - 文件选择用 `tauri-plugin-dialog`。
  - 网络是 reqwest + tokio，网卡枚举用跨平台的 `if-addrs`。
  - 没有串口。
- 打包要在 Mac 上做：`npm run tauri build`。`tauri.conf.json` 的 `bundle.targets` 现在只写了 `nsis`，到时改成 `["nsis", "dmg", "app"]` 或 `"all"`。图标 `icons/icon.icns` 已经生成好。
- **本地网络权限**：macOS 14 起，App 访问局域网（UDP 广播、连 192.168.x.x）要用户授权。
  - 需要在 Info.plist 里加 `NSLocalNetworkUsageDescription`，说明为什么要访问局域网。
  - UDP 广播可能还需要 `com.apple.developer.networking.multicast` 权利，要向 Apple 申请。申请不到时，至少“手动添加 IP”仍可用。
- 签名和公证：分发给别人要用 Developer ID 签名并公证，否则 Gatekeeper 会拦。
- 明文 HTTP：Tauri 后端直连设备，不经过 WebView，不受 ATS 限制。如果以后改成在前端直接 fetch，就要处理 ATS 例外。
- `gethostname` 在 Mac 上可能是 `xxx.local`，配对时会截到 32 个字符。
- 用 `rustup` 的 stable 即可（Mac 没有 MSVC/GNU 的问题）；记得 Rust 版本与 Tauri 版本的对应（见上文）。
