# Cardputer-Adv 空中飞鼠 / 演示遥控器

把 M5Stack Cardputer-Adv 变成一个 **BLE 复合 HID 外设**：默认是「遥控层」，常用动作一个键搞定；轻点 `Alt` 切到「打字层」当完整蓝牙键盘用；按住 `Opt` 就是空中飞鼠。屏幕是横屏的演示仪表盘：计时、页码、灵敏度、电量、蓝牙状态。

- 芯片：ESP32-S3FN8（8MB Flash，无 PSRAM）
- 框架：PlatformIO + Arduino + `M5Cardputer` 官方库 + NimBLE-Arduino 1.4.3
- HID 报告：Report ID 1 = 键盘(8B)，ID 2 = 鼠标(4B)，ID 3 = 多媒体(2B)
- BLE 名：`Cardputer Presenter`，Appearance 0x03C1（键盘），Just Works 绑定 + LE Secure Connections

## 屏幕（横屏 240×135）

Cardputer-Adv 的面板原生是 135×240 竖屏，板级定义里 `rotation_offset = 1`，所以 **`setRotation(0)` 才是 240×135 横屏**，`setRotation(1)` 会得到 135 宽的竖屏、240 宽的 sprite 直接被裁掉——早期版本界面歪着、缺一块就是这个原因。固件里仍然保留了"扫四档、取 240×135 那一档"的自检，换面板批次也不会翻车。

- 顶栏：`遥控`/`打字` 模式标签、`Alt 切层` 提示、蓝牙灯、电量百分比 + 电池图标
- 左面板 `计时`：大号 mm:ss 计时，绿色 `运行中` / 灰色 `已暂停`，超过 40 分钟计时变琥珀色
- 右面板 `页码`：大号页码，底部 `S1~S3 黑白` 灵敏度档 + 黑白屏提示
- 底部两颗大键帽：`上页`(DEL) / `下页`(SPACE)，小字是对应的物理键
- 按住 `Opt` 时主区整块换成橙色 `空中飞鼠` 面板
- 轻点 `Alt` 切层时，屏幕正中弹 0.9 秒 `已切到 遥控层` / `已切到 打字层`

### 中文字形怎么来的（关键坑）

M5GFX 自带的 `efontCN` 全量字库 `lgfx_efont_cn.c` 有 **17MB**（含 12/16/24px、正体/粗体/斜体十几套点阵），直接链接进 3.34MB 的 app 分区必爆。

但实际上编译带 `-ffunction-sections -fdata-sections --gc-sections`，链接器会按符号丢弃没引用的数组——只要引用 `fonts::efontCN_16` 这一套，实际只进 Flash **约 310KB**（实测 797,789 → 1,108,385 字节）。所以中文是官方 16px 点阵，不用自己描字模。

- 汉字定宽 16px、ASCII 8px，行高 16；`tools/efont_metrics.py` 可直接解析字库二进制离线算宽度
- 大数字（计时、页码）继续用 `FreeSansBold18pt7b`，比点阵中文更精神
- 字号 2 倍缩放用 `canvas.setTextSize(2)`（启动页标题 `演示遥控器` 就是 32px）

文字宽度按字库真实 advance 量过，设备启动会打印自检（`[UI] 遥控=32 … 滚轮提示=184`），240 宽装得下不压字。

## 键位

### 遥控层（默认，屏幕标签 `遥控`）

只留两条单键，按住就是翻页，别的都不用记：

| 按键 | 作用 |
| --- | --- |
| 空格（键帽印 `space`） | `PageDown` 下一页，页码 +1 |
| `del` 键（就是退格 / Backspace） | `PageUp` 上一页，页码 −1 |

> 屏幕上键帽小字写的 `SPACE` / `DEL` 就是这两个物理键。Cardputer 的键盘上 backspace 印的是 **`del`**，没有单独的 "BKS" 字样。

其他仍然可用：`;` / `'` 音量 ±、`B` / `W` 黑屏白屏、字母数字照常打字。想开始放映、退出放映，按 `Fn`+`5`、`Fn`+`` ` ``（见打字层表）。

### 打字层（轻点 `Alt` 切换，屏幕标签 `打字`）

> ⚠️ 这里的 `Alt` **不是切输入法**，它切的是这块板子自己的键位层：遥控层（空格/退格被改成翻页）↔ 打字层（所有键恢复成普通蓝牙键盘）。中文输入法在电脑上切（Win+空格 / Shift），板子只管发英文键码。

| 按键 | 作用 |
| --- | --- |
| 字母/数字/符号 | 正常打字（含 Shift 组合符号） |
| `Tab` / `Enter` / `del`(退格) | Tab / Enter / Backspace |
| `Fn` + `5` | 发 `F5`（开始放映），同时计时归零并启动 |
| `Fn` + `,` | 发 `PageUp`（上一页），页码 -1 |
| `Fn` + `/` | 发 `PageDown`（下一页），页码 +1 |
| `Fn` + `W` / `B` | 直接打字 `w` / `b`（PowerPoint 放映中白屏 / 黑屏） |
| `Fn` + `` ` `` | 发 `Esc`，同时停止计时 |

> `Alt` 已被征用为切层键，不再作为键盘修饰键发送；层选择存在 NVS（键 `tv`），断电记忆。切层瞬间屏幕正中会弹一条 `已切到 遥控层` / `已切到 打字层`，顶栏标签同步变色，按一下没反应就是没检测到 `alt`（会在串口打 `[CFG] layer=...`）。

### 按住 `Opt`（左拇指位）：飞鼠

| 操作 | 作用 |
| --- | --- |
| 转动机身 | 光标移动（重力方向自动对齐，横竖握都成立） |
| 空格 | 鼠标左键 |
| `del` 键 | 鼠标右键 |
| `Ctrl` | 鼠标中键 |
| `Fn` + `↑` / `↓` | 滚轮上 / 下 |
| 松开 `Opt` | 回到键盘，并补发一次空报告防止粘键 |

### `Fn` 设置层（不出字符，直接改参数并写 NVS）

| 组合 | 作用 |
| --- | --- |
| `Fn` + `Q` / `T` | 灵敏度 − / +（三档，屏幕 `S1`~`S3`） |
| `Fn` + `E` | 循环俯仰轴 X+ / X− / Y+ / Y−（换握持方向时用） |
| `Fn` + `R` | 左右反向 |
| `Fn` + `A` | 陀螺零偏重新标定（放置静止 1 秒） |

## 编译与烧录

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -d <项目目录> -t upload
```

`platformio.ini` 里已经写死 `upload_speed = 115200` + `upload_flags = --no-stub`：Cardputer-Adv 的 USB-Serial/JTAG 在切波特率时必掉线，普通 stub 模式烧不进去。

串口是 `COM6`（VID_303A&PID_1001）。**每次打开串口都会让板子复位**（USB_UART_CHIP_RESET），所以看启动日志要用"打开→读几秒→关闭"的循环，不能长连 monitor。串口命令：`g` dump IMU、`i` 打印屏幕方向与 UI 自检、`r` 重置配置、`?` 帮助。

## Windows 配对

1. 板子上电，屏幕显示启动画面。
2. Windows 设置 → 蓝牙和其他设备 → 添加设备 → 选 `Cardputer Presenter`。
3. 免配对码（Just Works），系统会自动装 HID 驱动。

配对成功后设备管理器里应该出现：

- `符合蓝牙低能耗的 GATT 的 HID 设备`（HIDClass，状态正常）
- 其下三个子设备：`HID Keyboard Device` / `HID-compliant mouse` / `符合 HID 标准的用户控制设备`

如果没有子设备、或 HID 节点显示 Code 10，说明 Windows 缓存了旧的 GATT 数据库。清缓存重来：

```powershell
# 删掉该设备的所有 PnP 节点
Get-PnpDevice | Where-Object {$_.InstanceId -like '*70AF09DEF289*'} | ForEach-Object { pnputil /remove-device "$($_.InstanceId)" }
```

然后用 `tools/repair_ble.py`（先 `unpair()` 再重新 pair），Windows 才会重新做一次服务发现并重建 HID 节点。只删节点不重新配对是没用的——系统认为设备还"已配对"，不会重走发现流程。

> 远程桌面环境下 HID 输入不通（键盘鼠标会被 RDP 会话吃掉），测手感必须在本机物理桌面。

## 调试脚本

- `tools/scan_ble.py`：扫广播，确认名字/服务 UUID/Appearance
- `tools/probe_ble.py`：连上后枚举 GATT 服务
- `tools/pair_ble.py`：配对测试，打印加密/绑定状态
- `tools/repair_ble.py`：解除配对 → 重新配对（改完固件后强制 Windows 重新发现服务）
- `tools/font_metrics.py`：离线解析 M5GFX 字体 `xAdvance`，改 UI 前先量文字宽度
- `tools/efont_metrics.py`：离线解析 `efontCN_16` 点阵字库，算中文串宽度（汉字 16px、ASCII 8px）
- `tools/serial_dump.py`：打开 COM6 读 N 秒日志再关闭（只置 DTR，绝不拉 RTS），看启动自检用

跑脚本需要 Python 3 + `bleak`（`pip install bleak`）。

## 踩过的坑（给后来人）

1. **`NimBLEHIDDevice::startServices()` 之后必须再调 `NimBLEServer::start()`**。前者只是把 DIS/HID/Battery 三个服务登记进 NimBLE 的属性定义表，真正的建库和句柄分配在 `ble_gatts_start()` 里发生，也就是 `server->start()`。漏掉这一步的表现极具误导性：广播正常、能配对、Windows 甚至能生成 `符合蓝牙低能耗 GATT 的 HID 设备` 节点，但 HID 服务根本不在 GATT 数据库里（`getHandle()` 全返回 65535、bleak 枚举服务看不到 0x1812），驱动启动直接 Code 10。
2. Report 特征要在 `startServices()` **之前**创建（1.4.3 里 `createCharacteristic` 不会自动 start，服务 start 之后再加的特征不会被注册）。
3. 报告特征要**预置正确长度的初值**（键盘 8B、鼠标 4B、多媒体 2B），长度为空时 Windows 会按 0 字节报告解析，同样起不来。
4. ESP_LOG 默认走 UART0，USB CDC 上看不到；固件里用 `esp_log_set_vprintf()` 把日志改道到 `Serial`，否则 NimBLE 的错误行全是静默的——这次排查绕了很久就是因为这个。
5. Windows 的 HID 节点会缓存。改固件后必须删节点 + 解除配对 + 重新配对三步一起做，否则你测的是上一次的 GATT 数据库。
6. 串口方向别搞反：`DTR` 接 BOOT、`RTS` 接 EN，在 PowerShell 里把 `RtsEnable` 置 true 会把芯片按在复位里，什么都读不到（表现为"发命令没反应"）。
7. 中文别想着一把梭：`lgfx_efont_cn.c` 源文件有 17MB，但链接器按符号回收，**只引用 `efontCN_16` 这一套只进 310KB**。真正会踩的是：别把 `efontCN_12/16/24` 三套全用上（3×32px 放大也照样要占，见"中文字形"一节），也别在 UI 里指望 `FreeSans` 之类的 GFX 字体画汉字。

## 已知限制

- 只能同时连一台主机（NimBLE 单连接，没做多绑定管理）。
- Windows 的指针加速曲线不可控，同样转速下光标位移会随速度变化；灵敏度三档只是调增益，不是线性映射。
- 无 PSRAM，UI 用 240×135 的 sprite，别再加大的帧缓冲。
- 电池百分比取自 M5Unified 的 ADC 估算，±5% 量级，别当电量计用。
- 页码是本地计数（`Enter` 归 1，空格/退格 ±1），不是从 PC 读 PPT 真实页数。
- 遥控层里 `;` / `'` 被音量占用，想打分号/引号要切到打字层。

## 手感调参（想自己改的话）

指针速度在 `src/main.cpp` 头部这一段，改完重新 `pio run -t upload` 即可：

- `kGain[3]`：三档增益，单位 px/s 每 (deg/s)。当前 `{5.0, 8.5, 13.0}`（慢/正常/快）。嫌快就整体乘 0.7，嫌慢乘 1.5。
- `kDeadZone`：死区 0.55°/s，手抖引起的微漂就靠它；调大到 0.9 更稳但起步略钝。
- `kAccelDiv` / `kAccelCap`：甩动加速。转速每多 `45°/s` 增益 +100%，最多叠到 3.2 倍。想要"慢速精准、快速横扫"就把 `kAccelCap` 加大；想线性一点就设成 0。
- 单帧限幅 ±60px 在 `pointerStep()` 末尾，屏幕大、报告率低的地方可以提到 90。
