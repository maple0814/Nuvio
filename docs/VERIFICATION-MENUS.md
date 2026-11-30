# 菜单与设置入口整合验证

日期：2026-11-14。Windows 本机 Release 构建，界面测试 DPI 为 96；设置客户区继续保持 720 × 520 DIP。

## 本轮调整

- Dock 空白处与托盘右键统一为四个操作：管理固定应用、自动隐藏 Dock、设置、退出。两种入口继续使用各自现有材质与绘制方式。
- 管理固定应用直接定位到设置的固定应用页；已打开设置时复用窗口并切页，正在浏览扫描结果时回到固定列表。
- 应用图标右键只保留该项目的打开、启动实例、固定或取消固定、请求关闭窗口，以及设置入口。系统设置入口不再提供“启动新实例”；系统入口与回收站继续保持保护。
- 帮助、关于信息和按需资源统计集中到“帮助与关于”。重播动画不再作为日常菜单项；正常启动弹跳保留。
- 固定应用页将扫描来源收进“添加应用...”菜单，只提供开始菜单和用户自选目录两种来源。“重新扫描”只在扫描结果中出现，沿用当前来源。返回、搜索、固定与应用图标保留。
- 行为页将显示器、触底跨屏和全屏避让归为一组，托盘图标另成一组。恢复外观按钮仅在外观页显示。

## 自动验证

执行命令：

```powershell
.\scripts\build.ps1
.\scripts\test-settings.ps1 -Report out\reports\menus-consolidated\settings.json
.\scripts\test-tray.ps1 -Report out\reports\menus-consolidated\tray.json
.\scripts\test-interactions.ps1 -Report out\reports\menus-consolidated\interactions.json
```

| 范围 | 结果 |
| --- | --- |
| MSVC Release `/W4 /WX` 与 CTest | 构建成功，两个单元测试通过 |
| 设置回归 | 2,369 项检查通过；中英文文案、五页布局、来源菜单的键盘选择与取消、开始菜单和自选目录扫描、搜索、原生图标、固定与持久化、帮助和资源对话框；全局入口可从扫描结果回到固定列表 |
| 托盘回归 | 253 项检查通过；四项操作的顺序、中英文、键盘与勾选状态、直达固定应用页、复用已有设置窗口、退出、配置重启保留，以及模拟 Shell 图标丢失后的恢复 |
| 应用交互回归 | 86 项检查通过；系统和回收站菜单、应用菜单职责、通过键盘固定与取消固定、独立测试窗口的正常关闭，以及已有拖动、排序和配置迁移回归 |
| 设置重复开关 10 次 | GDI 91 → 91，USER 53 → 53 |
| 托盘菜单重复开关 10 次 | GDI 21 → 21，USER 20 → 20 |
| 用户配置保留 | `prototype.ini` 与 `pins.ini` 的 SHA256 均与测试前一致 |

本轮 Windows 拒绝了合成输入的前台激活，应用切窗与全屏测试窗口激活未完成自动验证，在交互报告中明确记录为未覆盖，未计作通过。Shell 恢复使用模拟通知，未重启 Windows Explorer。没有对用户应用执行关闭测试；关闭操作仅使用独立测试进程。

## 视觉检查

检查了中英文固定应用页、扫描结果、来源菜单、帮助与关于、行为页，以及 Dock、托盘和应用图标右键菜单的原生截图。确认菜单分隔、图标、选中状态和文字可读，新增控件未超出窗口边界。

截图与机器报告位于 `out/reports/menus-consolidated/`，其中：

- `tray-menu-zh.png`、`context-menu-zh.png`：收敛后的全局菜单。
- `add-apps-menu-1.png`、`settings-page-zh-6.png`：来源选择与固定列表。
- `settings-page-zh-5.png`、`settings-page-zh-4.png`：行为分组与帮助入口。
- `item-menu-running.png`、`item-menu-pinned.png`、`item-menu-recycle.png`：按项目类型显示的操作。
