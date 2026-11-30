# 快捷搜索验收

日期：2026-11-18。构建：Windows 11 x64、MSVC Release、C++20。

## 已交付范围

- 默认关闭的独立功能开关，配置缺省兼容旧版本。
- 自定义全局快捷键，默认 Ctrl+Alt+Space，可录入 F4 等功能键；注册冲突时保留原有效设置。
- 独立可聚焦搜索窗口，按结果数量收缩，最多显示六个完整结果行，更多结果可滚动。
- 开始菜单、AppsFolder 和固定应用发现；可选的便携应用目录。
- 内存匹配、稳定排序、中文和英文、多关键词、程序文件名与路径匹配。
- 后台应用目录缓存、目录变更通知和按可见行加载的异步图标。
- 上下键选择、Enter 打开/切换、Shift+Enter 请求新实例、鼠标单击打开、Esc 关闭。
- 输入法组词期间的 Enter 保护；中英文设置与搜索窗口。

设置中的「仅搜索应用」默认开启；关闭后应用结果先显示，Everything 索引中的文件异步追加。结果分别显示「应用」「文件」标签。Everything 未运行、索引未就绪或查询超时时，应用结果继续可用，状态栏显示文件查询状态。

便携版 Everything 1.4.1.1032 使用隔离的 200,002 条文件清单（20 万条合成路径和两条真实测试文件）。40 次热查询从设置输入到列表出现文件结果的 P50 为 24.8 ms，P95 为 27.3 ms，最大 32.8 ms。耗时包含跨进程测试和轮询列表，未计入首次建索引或显示器呈现；此结果不代表用户多盘索引的延迟。连接时通过 40 项快捷搜索检查，断开后通过 39 项，设置回归通过 2696 项。

本轮报告：[连接 Everything](../out/reports/quick-search/verification-everything.json)、[未运行 Everything](../out/reports/quick-search/verification-no-everything.json)、[设置回归](../out/reports/quick-search/settings-regression-mixed.json)。[混合结果截图](../out/reports/quick-search/search-mixed-zh.png)。

## 可复现命令

先关闭 WinDock，再执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\test-quick-search.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\test-settings.ps1 -Report .\out\reports\quick-search\settings-regression.json
.\out\build\release\dock_quick_search_tests.exe
```

快捷搜索脚本备份并恢复用户配置、固定项和应用缓存，使用独立快捷方式启动测试窗口。默认测试要求 Everything 不在运行。添加 `-IndexedFixture` 可测试真实 IPC；事先用 Everything 加载包含 `WinDock Search Fixture.txt` 和此仓库 `README.md` 的隔离索引。

## 自动测试与实测

Release 构建启用 `/W4 /WX`。三个 CTest 测试组为布局、应用管理和快捷搜索模型，均已通过。快捷搜索模型包含 623 次断言检查，覆盖排序、多关键词、中文、文件名、空目录、结果上限、快捷键合法性、Windows 注册冲突与取消扫描。

原版实际窗口测试覆盖 33 项：开关、冲突回退、中英切换、全局快捷键、F4 录入、重启保存、启动时快捷键冲突、上下键选择、搜索与无结果状态、模拟输入法组词保护、目录增删通知、带参数快捷方式启动、鼠标单击、失焦关闭、重复唤出与资源回收。输入法测试通过发送组词生命周期消息验证保护逻辑，不能代替各种真实输入法的手动候选窗验证。

完整设置回归通过 2664 项检查，包含新增导航、中英文快捷搜索页面布局及原有设置、应用扫描、菜单与设置窗口资源回收。原脚本的异步等待已修正：扫描完成以按钮恢复为「重新扫描」为准，搜索结果等待输入延迟结束后断言，并按来源目录确认目录切换。

本机窗口测试目录为 159 个应用，包含一个隔离测试应用。窗口测试的时间由外部进程计量：更新编辑框文本后，要求窗口及子控件立即重绘，统计至返回；包含跨进程消息与强制绘制，不等同于显示器最终呈现延迟。

| 项目 | 本轮结果 |
| --- | --- |
| 输入到强制重绘完成，100 次应用查询 | P50 15.91 ms，P95 37.05 ms，最大 50.72 ms |
| 本次进程首次唤出并获得焦点 | 71.12 ms，单次结果；不作为热启动分位数 |
| 12 次后续唤出并获得焦点 | 23.89–40.81 ms；测试包含每 10–20 ms 检查窗口就绪的采样间隔 |
| 12 次开关前后 GDI 对象 | 61 → 61 |
| 12 次开关前后 USER 对象 | 30 → 30 |
| 500 条合成应用目录，仅匹配与排序 | P95 约 0.05 ms |
| 5,000 条合成应用目录，仅匹配与排序 | P95 约 0.5 ms |

合成目录的数字只反映搜索模型，不包含窗口重绘、应用发现或图标加载。工作集与提交量记录在原始报告中；该快照包含设置、搜索、Shell 调用等本轮历史，不是功能关闭时相对基线的净增量，也不能据此声称已达到项目 30 MiB 总工作集目标。

原始报告还包含初始关闭、开启未显示、显示中和搜索关闭后的 500 ms 资源采样。采样可能与启动或目录刷新重叠；例如测试夹具在应用目录写入工作目录标记，会再次触发目录刷新。因此这几次 CPU 样本不构成长时间空闲 CPU 的验收结果。

原始报告：[窗口测试](../out/reports/quick-search/verification.json)、[设置回归](../out/reports/quick-search/settings-regression.json)。

界面截图：[中文设置](../out/reports/quick-search/settings-zh.png)、[英文设置](../out/reports/quick-search/settings-en.png)、[搜索窗口](../out/reports/quick-search/search-zh.png)。

## 保留边界

- AppsFolder 与开始菜单覆盖系统可发现的启动入口，不通过全盘扫描承诺找到所有便携程序。缺少注册入口的程序可手动补充目录。
- 打包应用的目录在唤出时按需刷新，最短间隔 60 秒；开始菜单与补充目录采用文件变更通知。
- 传统应用、PWA 和打包应用的身份合并仍受项目原有窗口身份识别边界约束。Shell 应用发现已接入，但尚未逐个验证本机所有第三方应用的激活行为。
- 没有进行真实混合 DPI 多屏、全屏游戏、各家中文输入法或小时级稳定性验收。
- 文件只来自 Everything 已建立的文件名与路径索引。实测覆盖隔离索引和未运行状态；未测量用户实际索引的冷查询或全部搜索场景。
