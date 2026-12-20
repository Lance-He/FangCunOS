# FangCunOS UI 字体来源

由 `fangcunos/tools/gen_ui_font.py` 生成，不要手工编辑本目录下的 ttf。

| 项 | 内容 |
| :--- | :--- |
| 源文件 | `firmware/sdcard/fonts/ChillDuanSansVF.ttf`（ChillDuanSans VF 1.300，SIL OFL 1.1，许可原文见本目录 `OFL.txt`） |
| 源文件 SHA-256 | `966286fc44907d4123528e1efb98c08e51fff013cd083140fdad1bf6b593555c` |
| fontTools | 4.56.0 |
| 生成命令 | `python tools/gen_ui_font.py`（在 `fangcunos/` 下） |
| 改名 | 族名 `FangCunOS UI`（OFL 修改版不得使用保留字体名 'Duan'、'Source'）；name 表 0、13、14 号版权与许可记录原样保留 |

| 文件 | 字重 | 字符数 | 大小 | SHA-256 |
| :--- | :--- | :--- | :--- | :--- |
| `fangcun_ui_regular.ttf` | wght 450 | 3898 | 1032648 B（上限 1887436） | `eac3787c7bd001b6ec628d409cea1360c59a6c664f63df13c5dcc93460a70349` |
| `fangcun_ui_bold.ttf` | wght 700 | 504 | 102888 B（上限 314572） | `2bb5018149f23ed6efad19c63ed1ddc9c774b890d255b5b522cde6acb9601fc1` |

步骤：`fontTools.varLib.instancer` 固定 wght → `fontTools.subset`（去掉 hinting、GSUB/GPOS/GDEF/STAT）→ 改名。

常规体字符集：ASCII 可打印字符、GB2312 一级汉字 3755 个、常用中文标点、`… · × ← → ▲ ▼`、界面用字。
粗体字符集：ASCII 可打印字符、界面用字。粗体缺的字由 `fc_ui` 从常规体合成加粗。

界面用字扫描目录：`apps_builtin/`、`components/fc_services/`、`components/fc_api/`、`main/`（`.c` / `.h` 字符串字面量，共 111 个文件）。

本次扫描到的非 ASCII 界面用字（409 个）：

```
°·×—“”•…⇧⌫☃、。一三上下不与专世丝个中为丽之乐事二五人仅仍从以件任会位低作你使供促保信值停储像充先光克入全六共关其兹内再写准出击分创删到制刷前功加务动勿包匠区升华单占卡即厂压原双发取口只可台号同名后听启和响哪唤器四回固在地址坏型墨声处备复外大天失奇奔好字存它安完定容密寸对封将小少尔就尽屏山崩左已常幕年并序应度建开异式弱强当录影微心志忘忙快态思总恢息感慢成截所手才打扫找把拔拦择括拿持挂按损接描提插摸播操支收改放故效数整文断新方无日旧时星是显暂更最月有期未本机条来板极构标校核格桌次欢正此步残母每水永求池沉没法注浅测海浸消淀清温溃源满灰灵点烧热爱片版物状狗独理生用由电画界留白的目省看眠睡知短码硬确示种秒程稍空立符第简簇系素级纸线络统绪续缺网置考耗联能脑自致芯藏行被要解触计认记设试误请读谧败赴起超足软载输过运返还这进远连退选通速造部都配醒里重量钟锁错键长门闪闭闲间阅阴除隐障雪需静面音页项颂验默龘（），：？
```
