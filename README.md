# Nuvio

Nuvio（原名 WinDock）是 Windows 上的轻量原生 Dock。它可以启动和固定应用、切换窗口，也提供多屏顶部状态栏、快捷搜索和独立的剪贴板历史。

当前稳定版为 **0.3.7**。[发布说明](docs/releases/v0.3.7.md)

[使用介绍](#使用介绍) · [开发介绍](#开发介绍)

## 使用介绍

### 安装和更新

当前源码面向 Windows 10 22H2 和 Windows 11，均为 x64。系统不支持毛玻璃背景时，相关界面会使用不透明背景。已发布版本的系统要求以对应发布说明为准。[下载最新发布版](https://github.com/maple0814/Nuvio/releases/latest)

| 文件 | 用法 |
| --- | --- |
| `Nuvio-win-x64-Portable.exe` | 放在可写目录后双击运行。配置与固定项保存在旁边的 `WinDockData` 文件夹。更新时退出 Nuvio，再替换 EXE。 |
| `Nuvio-win-x64.msi` | 双击打开 Windows Installer。可选择当前用户或所有用户安装。首次安装时选择父文件夹，安装程序会自动补上 `Nuvio` 子目录。已选择 `Nuvio` 文件夹时直接使用该目录。 |

- 从 WinDock 迁移时，先从托盘或 Dock 右键退出旧版，再运行新版安装包。安装版继续使用 `%LOCALAPPDATA%\WinDock` 中的设置和固定项。便携版放在原目录即可读取已有的 `WinDockData`。
- Nuvio 启动时及持续运行中的每 24 小时检查更新。也可打开 **设置 → 帮助与关于 → 检查更新**。当前用户安装版会在后台下载更新，提示下载完成后退出并重新打开 Nuvio 即可应用。便携版可点「下载更新」打开发布页，退出 Nuvio 后替换 EXE，原有 `WinDockData` 文件夹继续使用。
- 如果最初使用 0.3.3 或更早的 MSI 安装，请使用应用内更新。若必须重新安装，先把安装目录内的剪贴板历史和个人文件备份到其他位置，再卸载旧版。
- 发布文件未做 Authenticode 签名，Windows SmartScreen 可能提示。

### 使用 Dock

- **打开设置**。右键点 Dock 空白处并选择「设置」，或单击 Nuvio 托盘图标。如果找不到托盘图标，可查看 Windows 任务栏的隐藏图标区。默认界面为英文，可在 **Settings → Appearance → Display language** 切换为中文。
- **打开或切换应用**。单击图标打开应用或切换到已有窗口。应用有多个窗口时，从弹出的列表选择。按住 `Shift` 单击可请求启动新实例。
- **固定和整理项目**。将应用、快捷方式、文件或文件夹拖入 Dock 固定。也可在 **设置 → 固定应用 → 添加应用…** 扫描开始菜单或自定义目录，按名称或路径筛选并双击固定。拖动固定图标可排序，拖离 Dock 或使用右键菜单可取消固定。取消固定后，仍在运行的应用会留在中间区域。
- **调整外观和行为**。Dock 页可调整图标大小、自动隐藏和系统入口。外观页可设置底板材质、颜色、不透明度、边框、圆角和语言。行为页可设置开机自启动、启动显示器、触底跨屏、全屏避让和托盘图标。
- **选择触底方式**。在 **设置 → Dock** 开启「自动隐藏 Windows 任务栏」后，默认使用「分区唤出」。底边中央唤出 Dock，移向两侧会收起 Dock 并唤出任务栏。选择「仅唤出 Dock」后，整条底边都只唤出 Dock，包括左右下角。关闭触底跨屏时，在任一屏幕触底都会唤出固定屏幕上的 Dock。两种模式下都可以按 Win 键打开开始菜单，任务栏展开期间会暂停唤出隐藏的 Dock。
- **显示时间和唤出 Dock**。在 Dock 页开启时钟后，可选择左右位置和星期全称或简称。上行显示到秒，下行显示日期和星期。行为页可设置唤出快捷键，默认为 `Ctrl + Alt + D`。
- **查看帮助和退出**。在 **设置 → 帮助与关于 → 操作帮助…** 查看软件内的中英文帮助。右键点 Dock 空白处或托盘图标，选择「退出 Nuvio」。

### 顶部状态栏

默认在每块显示器顶部显示当前应用名称、托盘图标和时钟。单击应用名称可选择它的窗口，左侧还有电源菜单和显示桌面按钮。点击右侧的 Nuvio 图标可打开设置。

在 **设置 → 顶部状态栏** 中可开启窗口标题、选择要显示的托盘程序，或单独调整状态栏的材质、颜色和不透明度。可在同一页关闭整条状态栏。

### 快捷搜索

1. 在 **设置 → 快捷搜索** 打开「启用快捷搜索」，按 `Ctrl + Alt + Space` 唤出。同一页可修改快捷键、窗口宽度和背景主题。
2. 每次打开快捷搜索时默认选中应用图标，输入关键词即可搜索应用。应用结果会过滤「卸载微信」等卸载快捷方式。点击文件图标可切换到文件搜索，再点一次已选图标可同时搜索应用和文件。应用筛选支持列表和网格，剪贴板图标可打开独立历史面板。
3. 文件搜索需要 Everything 正在运行。当前源码在 **设置 → 快捷搜索** 提供「下载 Everything」入口，也可直接访问官网。选择安装版或便携版，启动后等待索引完成。Nuvio 只查找 Everything 已索引的文件，应用搜索可独立使用。[Everything 官方下载](https://www.voidtools.com/downloads/)
4. 用 `↑` / `↓` 选择结果，按 `Enter` 打开，或直接单击结果。应用分类支持 `Shift + Enter` 请求新实例，`Esc` 收起面板。

### 剪贴板历史

1. 在 **设置 → 剪贴板** 打开「启用剪贴板历史」并确认保存目录。MSI 安装版的目录选择器优先定位到安装根目录下的 `ClipboardHistory`，便携版从其配置目录开始选择。剪贴板历史可独立于快捷搜索使用，快捷键也可单独修改。
2. 在其他应用中复制文本或图片，再按 `Ctrl + Alt + V` 打开历史。窗口默认显示在当前屏幕的右下角。可在 **设置 → 剪贴板 → 弹出位置** 选择四个角落之一（竖向）或屏幕中央（横向）。用 `Ctrl + F` 聚焦搜索框，输入关键词搜索全文，可同时按类型、日期和「只看置顶」筛选。自定义日期支持分别设置起始和截止日期。「重置」清除全部筛选和关键词。置顶记录排在最前面，各组按时间倒序排列。每页 50 条，多页时用标题栏箭头翻页。
3. 将鼠标悬停在记录上即可预览文本、链接或图片。四角模式下，预览优先向屏幕内侧展开。用 `↑` / `↓` 选择记录，`Ctrl + P` 置顶或取消置顶。按 `F2` 展开文本全文或图片预览，切换记录时预览会同步更新。再按 `F2` 或 `Esc` 收起预览。
4. 点击「复制」保留窗口，方便继续浏览。双击记录或按 `Enter` 复制并关闭窗口，再切回目标应用粘贴。右键「剪切」会在复制成功后移除记录，「删除」只移除历史记录。

文本和图片保存在所选目录，重启后仍可查询。关闭功能会暂停录制，切换目录后旧记录保留在原目录。历史文件为本地明文，建议选用仅自己可访问的目录。

### 使用任务管理器

按默认快捷键 `Ctrl + Alt + T` 打开任务管理器，也可从 Dock 空白处或 Nuvio 托盘的右键菜单打开。在 **设置 → 任务管理器** 中可修改快捷键、开启双击触发或关闭快捷键。组合键被其他程序占用时，设置页会显示提示，菜单入口仍可使用。

- 使用 `Ctrl + 1` 至 `Ctrl + 5` 直接打开进程、性能、启动、服务和端口占用页面，或用 `Ctrl + Tab` 切换到下一页。
- 进程页可在列表、进程树和资源分布之间切换。性能页显示 CPU、内存、磁盘、网络和 GPU 的实时读数及最近 60 秒曲线。「会话历史」仅保留本次会话最近 60 次采样。关闭或最小化窗口后暂停采样。
- 启动页可查看启动命令和来源，启用或禁用支持的启动项。服务页可按状态筛选，并在权限允许时启动、停止或重启服务。
- 端口占用页可按 TCP、UDP 或连接状态筛选，搜索端口、进程、地址或 PID。选中可识别的端点后，点击「转到进程」定位所属进程。
- 搜索进程名称、PID、路径或窗口标题，选择「窗口应用」可筛选有可见窗口的进程。点击列标题可切换名称、PID、CPU、内存与 I/O 排序。CPU 以整机总量为基准，内存为工作集，I/O 为进程读写吞吐量。
- 双击或按 Enter 切换到进程窗口。选中进程后可打开文件位置，右键可复制路径。按 Delete 或点击「结束进程」后需确认，Nuvio 会校验进程身份并保留系统关键进程和自身。
- 使用 Ctrl + F 聚焦搜索、F5 刷新并继续采样、Esc 收起窗口。暂停时保留当前数据，刷新期间保持选中的进程。

### 设置和数据位置

- 快捷搜索与剪贴板默认关闭。Dock、快捷搜索、剪贴板和任务管理器可各自设置快捷键，并选择单按或连按两次触发。快捷键支持组合键或 `F4` 等功能键，`Esc` 取消录入，冲突时保留原绑定。`Tab` / `Shift + Tab` 在面板控件间移动。
- 快捷搜索宽度可设为 420–900 DIP，默认 600，实际宽度受屏幕工作区限制。快捷搜索与剪贴板共用浅色、深色和跟随系统三种主题。快捷搜索中的「添加应用目录」用于补充所选目录内的 EXE 和快捷方式。
- 安装版在 `%LOCALAPPDATA%\WinDock` 保存 `prototype.ini` 和 `pins.ini`。便携版在 EXE 同目录的 `WinDockData` 保存这些文件。备份时请同时保留所选的剪贴板历史目录。
- 剪贴板历史用 `history.sqlite3` 保存文本、时间和置顶状态，`images` 保存原图及缩略图。首次打开旧目录时会自动导入 `history.jsonl`，已导入的记录从旧文件移除，无法解析或内容冲突的行原样保留。删除时遇到被占用的图片，后台会定期重试，重启后也会继续清理。
- 在「设置 → 剪贴板」中可设置保留时长和内容容量上限，默认均为不限。启用后会立即清理过期内容，超出容量时按从旧到新的顺序永久删除未置顶的记录。置顶记录免于清理。容量按未置顶文本的 UTF-8 字节数和图片、缩略图文件大小计算，数据库索引和文件结构另占空间。
- 图片可按「图片」或尺寸（如 `1920×1080`）搜索。每条文本最多 32,768 个 UTF-16 代码单元，单张图片解码后最多 64 MiB。系统剪贴板中的文件和标记为不进入历史的内容会跳过。

## 开发介绍

### 本地构建

需要 Visual Studio 的“使用 C++ 的桌面开发”工作负载，包括 MSVC、Windows 11 SDK 和 C++ CMake 工具。Windows SDK 用于编译，应用以 Windows 10 的 Win32 API 为基线，并在运行时判断系统是否提供较新的 DWM 效果。

在项目目录执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

脚本在当前进程加载 Visual Studio 的 x64 开发环境，默认构建 Release 并执行 CTest。Debug 与便携开发构建分别使用 `-Preset debug` 和 `-Preset portable`。

也可以使用 Visual Studio 的“打开文件夹”打开本项目，选择 CMake 预设。若直接使用 Ninja 预设，需要先进入 x64 Developer PowerShell，或由 IDE 提供工具链环境。

运行构建结果：

```powershell
.\out\build\release\Nuvio.exe
```

### 项目结构

Nuvio 使用 C++20 和 Win32。Direct2D 绘制 Dock 与设置界面，DirectWrite 排版文字，WIC 解码图标和图片。绘图表面覆盖 Dock 的活动区域，动画稳定后停止计时器。应用窗口变化通过 WinEvent 合并处理，触底跨屏通过 Raw Input 和单次停留计时触发。

| 模块 | 职责 |
| --- | --- |
| `src/dock_model.*`、`src/theme.hpp` | 布局、命中测试、动画数学与视觉参数 |
| `src/app.*`、`src/interaction.cpp` | Win32 消息、设置持久化、拖放、多屏定位、托盘与回收站 |
| `src/renderer.*`、`src/glass_ui.*`、`src/settings.cpp` | Dock 绘制、菜单与设置控件。设置窗口按需创建，切页时重建当前页控件 |
| `src/applications.*`、`src/installed_apps.*` | 快捷方式解析、固定项、窗口身份与分组、应用目录扫描 |
| `src/quick_search.*`、`src/quick_search_model.*`、`src/app_catalog.*` | 全局快捷键、搜索面板、应用匹配、后台目录与缓存 |
| `src/everything_provider.*` | 通过 Everything IPC 异步查询已索引文件 |
| `src/clipboard_history.*`、`src/clipboard_image.*` | 剪贴板历史的日志、图片、搜索和筛选 |
| `src/task_manager.*`、`src/process_monitor.*` | 任务管理器窗口、后台资源采样、进程搜索与操作 |
| `src/updates.*`、`src/diagnostics.*` | 更新检查、资源统计和测试报告 |
| `tests/`、`scripts/` | CTest 用例、Windows 界面回归、性能采样和打包脚本 |

应用图标在独立 COM 线程解码，经界面线程上传并按来源、图标索引和尺寸缓存。窗口身份优先使用显式 AppUserModelID，其次使用完整可执行文件路径。部分商店应用、终端托管窗口和浏览器 PWA 的身份识别仍有边界。图标来源和许可见 [图标说明](assets/icons/README.md)。

### 配置与兼容性

- 核心设置位于 `prototype.ini` 的 `[Dock]` 下。应用搜索使用 `QuickSearchEnabled`、`SearchHorizontal`、`SearchWidth`、`SearchTheme`、`SearchHotkeyModifiers`、`SearchHotkeyKey` 和 `SearchAppDirectory`。应用元数据保存到 `quick-search-v2.cache`，后台读取与校验。剪贴板使用 `SearchClipboardEnabled`、`ClipboardHistoryDirectory` 与独立的 `ClipboardHotkeyModifiers`、`ClipboardHotkeyKey`。`ClipboardPosition` 的 0–4 依次对应左上角、右上角、左下角、右下角（默认）和屏幕中央。`ClipboardRetentionDays` 和 `ClipboardRetentionMiB` 分别以天和 MiB 为单位，`0` 表示不限。
- `ShowSettingsItem` 和 `ShowDesktopItem` 控制两个系统入口。`ShowTrayIcon` 和 `FollowMouseMonitor` 默认开启。鼠标触底触发的目标显示器只在本次运行中使用，`Monitor` 仍作为启动位置和屏幕断开时的回退位置。
- `HideWindowsTaskbar=1` 时，`TaskbarDockOnly=0` 表示分区唤出（默认），`1` 表示仅唤出 Dock。关闭自动隐藏 Windows 任务栏会保留触底方式，退出 Nuvio 会恢复原来的任务栏设置。
- `pins.ini` 使用版本 1。升级时保留原有固定项，将旧自定义文件夹入口转为普通固定项，并用 `FolderShortcutMigrated=1` 记录迁移。配置优先用临时文件替换，固定项在遇到跨设备错误时改用带 `pins.ini.bak` 备份的复制流程。遇到未知配置版本时会报告错误并保留原文件。

### 测试与性能

历史构建、资源采样和交互验证见 [0.1 验证记录](docs/VERIFICATION.md)、[0.2 验证记录](docs/VERIFICATION-0.2.md)、[菜单整合验证](docs/VERIFICATION-MENUS.md)和[优化记录](docs/REFINEMENT.md)。

先关闭 Nuvio，在独占桌面会话中运行 `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\test-ui.ps1 -Preset release`。它会串行运行设置、边框、托盘、固定项、双屏、快捷搜索以及顶部状态栏外观和托盘联动用例。`-Preset debug` 可验证 Debug，`-Suite` 可指定用例。快捷搜索测试会根据 Everything 的连接状态验证在线查询或离线提示。已启动包含 `WinDock Search Fixture` 文件和 `README.md` 的隔离 Everything 索引时，可用 `-Suite quick-search -IndexedFixture` 验证应用和文件混合搜索。报告目录保留各套结果、日志和独立配置，不修改用户的设置、固定项或搜索缓存。

运行 `powershell -STA -NoProfile -ExecutionPolicy Bypass -File .\scripts\test-quick-search.ps1 -ClipboardOnly` 验证独立快捷键和 SVG 入口。在专用测试会话中加上 `-ClipboardFixture`，可验证后台捕获、图片回填和右键操作。使用 `-ClipboardFixture` 会覆盖系统剪贴板。

运行 `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\test-ui.ps1 -Suite taskbar-autohide` 验证分区和仅 Dock 两种触底方式，覆盖底边中央、两侧及角落、全屏恢复、Win 键退让、设置切换、重启和双屏往返。脚本还会模拟 `TaskbarCreated` 通知，测试结束时恢复系统任务栏设置、鼠标位置和前台窗口。

`out\build\release\dock_quick_search_tests.exe` 使用 500 条日志（450 条多行 Unicode 文本、50 张 PNG），自动验收日志加载、打开面板到绘制首屏、关键词与日期和类型组合筛选，单项限时 1 秒。面板测试在隔离的 Windows 窗口站中运行。

双屏验收需要至少两块实际显示器。测试校验合成输入实际到达目标屏幕，失败时记录 Raw Input 和边缘判定；全屏避让单独检查，Windows 若拒绝激活全屏测试窗口，会记录该项未验证。设置测试会临时切换 Windows 任务栏自动隐藏并验证恢复，运行期间请勿手动操作鼠标和键盘。
持续测试可运行 smoke-test.ps1 -Seconds 3600 或 -Seconds 28800，分别覆盖 1 小时与 8 小时动画循环；measure-live.ps1 同样支持最多 8 小时真实应用采样。长时间交互测试与空闲采样需要分别执行，尚未实测的时长不算通过。


```powershell
# 20 个图标，100% 绘制比例，12 秒自动测试
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-test.ps1

# 模拟 200% 绘制比例
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-test.ps1 -Scale 2

# 重复交互测试，可增加到 3600 秒
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-test.ps1 -Seconds 60 -Report .\out\reports\soak.json

# 真实窗口监听和分组开启，20 个测试固定项加本机临时运行项
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\smoke-test.ps1 -TrackApplications -Seconds 60

# 普通运行版本采样；Exercise 会暂时移动鼠标但不会点击/启动应用
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\measure-live.ps1 -Seconds 20 -Exercise
```

动画测试会显示 Dock，并自动执行放大、弹跳、隐藏和显示，然后自行退出。测试模式忽略鼠标输入，不读写用户设置，也不启动其他应用。默认是可复现的视觉样例；`-TrackApplications` 使用临时固定项和实际窗口事件、分组、运行状态，显示项数因此可能多于 `-Items`。

普通运行首次提供 File Explorer、本机可用应用和回收站入口，之后遵循已保存配置。纯视觉测试默认显示 20 个图标，使用本地应用或系统入口，缺失时使用系统图标降级；演示项不足时重复，以验证缓存复用。

JSON 报告包含私有工作集、总工作集、私有提交量、句柄和 GDI/USER 对象数。私有工作集通过 `QueryWorkingSet` 统计非共享驻留页；采样本身有少量开销。报告中的 CPU 百分比相对于单个逻辑核心。测试中的 200% 是绘制比例模拟，不等于已经完成真实混合 DPI 多屏验证。

报告还记录绘制耗时与活动动画帧间隔。自动化测试强制启用动画以覆盖相关路径；普通运行遵循 Windows 的动画设置。

内存采样约每秒一次，峰值是**采样峰值**，不保证捕获所有瞬时分配。GPU/DWM 开销未包含在这些数字中。当前软件渲染方案没有自建 GPU 纹理缓存，但系统桌面合成仍然需要资源。

#### 验收目标

单屏、约 20 个应用时，以**进程总工作集**作为主要验收口径，空闲争取不超过 30 MiB，常规交互争取不超过 50 MiB。这是完整产品的目标，不是原型已经证明的最终上限。

不通过清理工作集压低任务管理器数字。**30 MiB 的完整总工作集目标尚未达到**；私有工作集小于 30 MiB 不等于整个进程只占这么多。高 DPI、Shell 入口或第三方图标处理程序也可能使总工作集超过 50 MiB，当前没有硬上限保证。所有统计必须区分私有工作集、总工作集和提交量。

### 打包与发布

本地打包使用 `scripts/package.ps1`，还需 .NET 10 x64 运行时或 SDK。推送与 `CMakeLists.txt` 版本一致的 `v` 标签后，GitHub Actions 构建、测试并发布 MSI、便携 EXE 和 GitHub 生成的源码归档。安装版更新包和清单由独立的 `nuvio-updates` Release 提供。[发布指南](docs/RELEASING.md)

### 贡献和许可

项目代码使用 GPL-3.0-only。第三方组件保留各自的许可证。详见 [许可证](LICENSE)和[第三方声明](THIRD-PARTY-NOTICES.md)。

欢迎通过 GitHub Issues 或 Pull Requests 参与。[贡献指南](CONTRIBUTING.md) · [安全问题反馈](SECURITY.md) · [开发计划](docs/PLAN.md)
