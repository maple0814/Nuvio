#pragma once

namespace dock {
enum class Language : int { English = 0, Chinese = 1 };

struct UiStrings {
    const wchar_t* settingsTitle;
    const wchar_t* pageNames[10];
    const wchar_t* sizeLabel;
    const wchar_t* opacityLabel;
    const wchar_t* radiusLabel;
    const wchar_t* colorLabel;
    const wchar_t* languageLabel;
    const wchar_t* autoHideLabel;
    const wchar_t* hideTaskbarLabel;
    const wchar_t* hideTaskbarHint;
    const wchar_t* taskbarEdgeLabel;
    const wchar_t* taskbarEdgeModes[2];
    const wchar_t* taskbarEdgeHints[2];
    const wchar_t* systemItemsLabel;
    const wchar_t* showSettingsLabel;
    const wchar_t* showDesktopLabel;
    const wchar_t* showDockClockLabel;
    const wchar_t* showStatusBarLabel;
    const wchar_t* showStatusBarIconLabel;
    const wchar_t* showStatusBarApplicationLabel;
    const wchar_t* showStatusBarWindowTitleLabel;
    const wchar_t* statusBarDesktopLabel;
    const wchar_t* statusBarExplorerLabel;
    const wchar_t* statusBarPowerTooltip;
    const wchar_t* statusBarDesktopTooltip;
    const wchar_t* statusBarPowerLock;
    const wchar_t* statusBarPowerSleep;
    const wchar_t* statusBarPowerSignOut;
    const wchar_t* statusBarPowerRestart;
    const wchar_t* statusBarPowerShutDown;
    const wchar_t* statusBarPowerConfirm;
    const wchar_t* statusBarPowerError;
    const wchar_t* statusBarTrayLabel;
    const wchar_t* statusBarTrayHint;
    const wchar_t* statusBarTraySection;
    const wchar_t* statusBarTrayWindows;
    const wchar_t* statusBarTrayEmpty;
    const wchar_t* statusBarTrayDisabled;
    const wchar_t* statusBarTrayNotRunning;
    const wchar_t* statusBarTrayFolded;
    const wchar_t* statusBarTrayShown;
    const wchar_t* statusBarTrayHidden;
    const wchar_t* statusBarMaterialLabel;
    const wchar_t* statusBarOpacityLabel;
    const wchar_t* dockClockPlacementLabel;
    const wchar_t* dockClockPositions[2];
    const wchar_t* dockClockWeekdayLabel;
    const wchar_t* dockClockWeekdayFormats[2];
    const wchar_t* dockWakeShortcut;
    const wchar_t* doubleTapShortcut;
    const wchar_t* shortcutUnavailable;
    const wchar_t* systemSettingsName;
    const wchar_t* showDesktopAction;
    const wchar_t* presetNames[6];
    const wchar_t* languageOptions[2];
    const wchar_t* customColorLabel;
    const wchar_t* aboutText;
    const wchar_t* resourceButton;
    const wchar_t* footerPreviewing;
    const wchar_t* footerSaveError;
    const wchar_t* resetButton;
    const wchar_t* menuBrand;
    const wchar_t* menuOpen;
    const wchar_t* menuOpenSwitch;
    const wchar_t* menuNewInstance;
    const wchar_t* menuRemove;
    const wchar_t* menuKeep;
    const wchar_t* menuAddItems;
    const wchar_t* menuAutoHide;
    const wchar_t* menuSettings;
    const wchar_t* menuHelp;
    const wchar_t* menuAbout;
    const wchar_t* menuEndTask;
    const wchar_t* menuReplay;
    const wchar_t* menuQuit;
    const wchar_t* addItemsTitle;
    const wchar_t* addItemsBody;
    const wchar_t* resourceTitle;
    const wchar_t* helpTitle;
    const wchar_t* helpBody;
    const wchar_t* cannotOpen;
    const wchar_t* privateWorkingSet;
    const wchar_t* totalWorkingSet;
    const wchar_t* privateCommit;
    const wchar_t* handles;
    const wchar_t* runningDotsNote;
    const wchar_t* rendererNote;
    const wchar_t* savePinsErrorTitle;
    const wchar_t* addItemsErrorTitle;
    const wchar_t* materialLabel;
    const wchar_t* materialNames[3];
    const wchar_t* monitorLabel;
    const wchar_t* primaryMonitor;
    const wchar_t* fullscreenLabel;
    const wchar_t* emptyRecycleBin;
    const wchar_t* pinMoveUp;
    const wchar_t* pinMoveDown;
    const wchar_t* pinRemove;
    const wchar_t* pinnedHint;
    const wchar_t* systemPinHint;
    const wchar_t* recyclePinHint;
    const wchar_t* pinnedCount;
    const wchar_t* recycleName;
    const wchar_t* showTrayIconLabel;
    const wchar_t* trayIconUnavailable;
    const wchar_t* launchAtStartupLabel;
    const wchar_t* launchAtStartupUnavailable;
    const wchar_t* borderOpacityLabel;
    const wchar_t* followMouseMonitorLabel;
    const wchar_t* followMouseMonitorHint;
    const wchar_t* monitorFollowUnavailable;
    const wchar_t* scanInstalledApps;
    const wchar_t* rescanInstalledApps;
    const wchar_t* backToPinnedApps;
    const wchar_t* searchInstalledApps;
    const wchar_t* scanningInstalledApps;
    const wchar_t* cancelInstalledAppScan;
    const wchar_t* cancelingInstalledAppScan;
    const wchar_t* installedAppsScanCancelled;
    const wchar_t* installedAppsScanFailed;
    const wchar_t* installedAppsEmpty;
    const wchar_t* installedAppsNoMatches;
    const wchar_t* installedAppsFound;
    const wchar_t* pinInstalledApp;
    const wchar_t* appAlreadyPinned;
    const wchar_t* pinnedAppsFull;
    const wchar_t* installedAppsHint;
    const wchar_t* scanCustomDirectory;
    const wchar_t* chooseScanDirectoryTitle;
    const wchar_t* startMenuScanSource;
    const wchar_t* customDirectoryScanSource;
    const wchar_t* addAppsButton;
};

inline const UiStrings& Texts(Language language) {
    static constexpr UiStrings english{
        L"Nuvio Settings",
        {L"Dock", L"Appearance", L"Top status bar", L"Language", L"Help & about", L"Behavior", L"Pinned apps", L"Quick Search", L"Clipboard", L"Task Manager"},
        L"Icon size", L"Shelf opacity", L"Corner radius", L"Background color", L"Display language",
        L"Automatically hide Dock",
        L"Automatically hide Windows taskbar", L"Windows restores it when Nuvio closes.",
        L"Bottom edge", {L"Split edge", L"Dock only"},
        {L"Use the center for the Dock and either side for the taskbar.",
         L"Use the entire edge for the Dock. Press Win to open Start."},
        L"System items", L"Show Settings", L"Show Desktop",
        L"Show Dock clock", L"Show top status bar",
        L"Show Nuvio icon",
        L"Show current app", L"Show window title", L"Desktop", L"File Explorer",
        L"Power options", L"Show desktop and minimize all windows", L"Lock", L"Sleep", L"Sign out", L"Restart", L"Shut down",
        L"Save your work before continuing. Continue?", L"This action could not be started.",
        L"Show tray icons in Nuvio", L"Choose icons for Nuvio's top bar, including apps Windows recorded before they exited.",
        L"Tray icons", L"Windows taskbar settings", L"No tray apps have been recorded by Windows.",
        L"Enable the status bar and tray icons to choose individual apps.", L"Tray icon inactive. Your choice is saved.",
        L"Hidden by Windows", L"Shown in top bar", L"Hidden in top bar",
        L"Status bar material", L"Background opacity", L"Clock position", {L"Left", L"Right"},
        L"Weekday format", {L"Mon", L"Monday"},
        L"Show Dock shortcut", L"Double-press shortcut", L"Shortcut unavailable. Choose another.",
        L"Settings", L"Show Desktop",
        {L"Soft glass", L"Graphite", L"Midnight", L"Ocean", L"Rose", L"Custom color..."},
        {L"English", L"Chinese"}, L"Custom color",
        L"A lightweight Dock for Windows.\r\n\r\n"
        L"Icons: WhiteSur (GPL-3.0); Fluent Emoji Flat / Microsoft (MIT), via Iconify.",
        L"View resource usage",
        L"Previewing · Release to save", L"Could not save settings. Check the configuration file.",
        L"Reset appearance",
        L"Nuvio", L"Open", L"Open / switch to application", L"Launch new instance",
        L"Remove from Dock", L"Keep in Dock", L"Manage pinned apps...", L"Automatically hide Dock",
        L"Settings...", L"Help...", L"About Nuvio", L"Close app windows", L"Replay bounce animation", L"Quit Nuvio",
        L"Add apps to Nuvio",
        L"Open Settings > Pinned apps > Scan Start menu, or Scan folder... to choose your own application directory. Pin results to the left of the Dock.\r\n\r\n"
        L"Drag an app, shortcut, file, or folder onto the Dock.\r\n\r\n"
        L"Use a Windows shortcut (.lnk) for launch arguments or a custom working folder.\r\n\r\n"
        L"Right-click an item to keep it in or remove it from the Dock.",
        L"Nuvio / Resource usage", L"Nuvio Help",
        L"Dock\r\n"
        L"Click an icon to open the app or switch windows. Shift-click requests a new instance. Drag apps, shortcuts, files, or folders onto the Dock to pin them. Use Pinned apps > Add apps to scan for apps. Drag pinned icons to reorder or drag them out to unpin.\r\n"
        L"Right-click the Dock background or tray icon to open Settings or quit Nuvio. Move the pointer to the bottom edge to reveal a hidden Dock. When you enable taskbar auto-hide in Dock settings, Split edge uses the center for the Dock and either side for the taskbar. Choose Dock only to use the entire edge for the Dock. Press Win to open Start. The Dock waits while the taskbar is open.\r\n\r\n"
        L"Quick Search\r\n"
        L"Enable Quick Search in Settings, then press Ctrl + Alt + Space. Type to find apps and files together. Click an icon to filter, or click it again to show both. Use the arrow keys and Enter to open a result.\r\n"
        L"For file search, open Settings > Quick Search > Download Everything. Choose an installer or portable version from the official site, then launch Everything and wait for its index to finish.\r\n\r\n"
        L"Clipboard history\r\n"
        L"Enable history in Clipboard settings and choose a folder. Copy text or images, then press Ctrl + Alt + V or click the Clipboard icon in Quick Search. Both shortcuts can be changed in Settings.\r\n"
        L"Press Ctrl + F to search. Filter by type, date or pinned items. Ctrl + P toggles pinning. F2 shows or hides text and image previews. Click Copy to keep browsing, or double-click or press Enter to copy and close. Right-click to cut or delete. Turning history off pauses recording and keeps saved entries.\r\n\r\n"
        L"Updates\r\n"
        L"Nuvio checks on startup. Use Help & about > Check for updates to check manually. With a per-user installation, quit and reopen Nuvio once the update has downloaded. For the portable edition, quit and replace the EXE with the new download.",
        L"Cannot open:",
        L"Private working set: ", L"Total working set: ", L"Private commit: ", L"Handles: ",
        L"Running dots indicate eligible windows, not all background processes.",
        L"The Dock and window picker use the selected material. Settings use an opaque background.",
        L"Nuvio - Cannot save pins", L"Nuvio - Cannot add items",
        L"Dock material", {L"Solid", L"Frosted", L"Clear glass"},
        L"Display", L"Follow primary display",
        L"Hide Dock over fullscreen apps",
        L"Empty Recycle Bin...",
        L"Move up", L"Move down", L"Unpin",
        L"Reorder or unpin the selected app.",
        L"System shortcut. Visibility is set in Dock.",
        L"Recycle Bin stays at the right.", L"pinned items", L"Recycle Bin",
        L"Show tray icon",
        L"Could not show the tray icon. Check that Windows Explorer is running.",
        L"Launch at startup",
        L"Could not change the startup setting.",
        L"Border opacity",
        L"Move Dock to the display at the pointer's bottom edge",
        L"Pause at a display's bottom edge to bring Dock there. The display above is used at startup or when this is off.",
        L"Could not enable display switching. Mouse input registration failed.",
        L"Scan Start menu", L"Scan again", L"Back to pinned apps", L"Search",
        L"Scanning apps...", L"Cancel scan", L"Stopping scan...", L"Scan cancelled.",
        L"Could not scan apps. Please try again.",
        L"No launchable apps found. Try choosing another application folder.",
        L"No matching apps. Try another name.", L"apps found",
        L"Pin to Dock left", L"Already pinned", L"Dock is full (34 items). Unpin an item to add another.",
        L"Search by name or path; select an app to pin.",
        L"Scan folder...", L"Choose an application folder to scan",
        L"Source: current user and shared Start menu shortcuts.", L"Source folder: ", L"Add apps..."
    };
    static constexpr UiStrings chinese{
        L"Nuvio 设置",
        {L"Dock", L"外观", L"顶部状态栏", L"语言", L"帮助与关于", L"行为", L"固定应用", L"快捷搜索", L"剪贴板", L"任务管理器"},
        L"图标大小", L"底板不透明度", L"圆角半径", L"背景颜色", L"界面语言",
        L"自动隐藏 Dock",
        L"自动隐藏 Windows 任务栏", L"退出 Nuvio 后会恢复原来的任务栏状态。",
        L"触底方式", {L"分区唤出", L"仅唤出 Dock"},
        {L"底边中央唤出 Dock，两侧唤出 Windows 任务栏。",
         L"底边任意位置都只唤出 Dock。按 Win 键可打开开始菜单。"},
        L"系统入口", L"显示系统设置", L"显示回到桌面",
        L"显示 Dock 时钟", L"显示顶部状态栏",
        L"显示 Nuvio 图标",
        L"显示当前应用", L"显示窗口标题", L"桌面", L"文件资源管理器",
        L"电源选项", L"显示桌面并最小化所有窗口", L"锁定", L"睡眠", L"注销", L"重启", L"关机",
        L"请先保存正在处理的工作。是否继续？", L"无法启动此操作。",
        L"在 Nuvio 中显示托盘图标", L"为 Nuvio 顶栏选择托盘图标。Windows 已记录的应用退出后仍可设置。",
        L"托盘图标", L"Windows 任务栏设置", L"Windows 尚未记录托盘程序。",
        L"开启顶部状态栏和托盘图标后，可选择要显示的程序。", L"托盘图标当前未运行，仍可保存选择。",
        L"Windows 已折叠", L"在顶部栏显示", L"已在顶部栏隐藏",
        L"状态栏材质", L"背景不透明度", L"时钟位置", {L"左侧", L"右侧"},
        L"星期格式", {L"周一", L"星期一"},
        L"唤起 Dock 快捷键", L"双击快捷键唤起", L"快捷键不可用，请更换一个。",
        L"系统设置", L"回到桌面",
        {L"浅色玻璃", L"石墨灰", L"午夜黑", L"海洋蓝", L"玫瑰色", L"自定义颜色..."},
        {L"English", L"中文"}, L"自定义颜色",
        L"轻量、原生的 Windows Dock。\r\n\r\n"
        L"图标：WhiteSur（GPL-3.0）；Fluent Emoji Flat / Microsoft（MIT，Iconify）。",
        L"查看资源占用",
        L"正在预览 · 松开后保存", L"设置保存失败，请检查配置文件。",
        L"恢复外观默认值",
        L"Nuvio", L"打开", L"打开 / 切换到应用", L"启动新实例",
        L"从 Dock 移除", L"固定到 Dock", L"管理固定应用...", L"自动隐藏 Dock",
        L"设置...", L"操作帮助...", L"关于 Nuvio", L"关闭应用窗口", L"重播弹跳动画", L"退出 Nuvio",
        L"添加应用到 Nuvio",
        L"在“设置 > 固定应用”中点击“扫描开始菜单”，或通过“扫描自定义目录...”选择程序目录，选中结果后即可固定到 Dock 左侧。\r\n\r\n"
        L"将应用、快捷方式、文件或文件夹拖到 Dock 上即可添加。\r\n\r\n"
        L"如需启动参数或指定工作目录，请使用 Windows 快捷方式（.lnk）。\r\n\r\n"
        L"右键点击 Dock 项目可固定或移除它。",
        L"Nuvio / 资源占用", L"Nuvio 操作帮助",
        L"Dock\r\n"
        L"单击图标打开应用或切换窗口，按住 Shift 单击可请求新实例。将应用、快捷方式、文件或文件夹拖入 Dock 即可固定，也可在「固定应用 → 添加应用」中扫描。拖动固定图标可排序，拖离 Dock 可取消固定。\r\n"
        L"右键点击 Dock 空白处或托盘图标，可打开设置或退出 Nuvio。Dock 隐藏时，将鼠标移到屏幕底边即可唤出。在 Dock 设置中开启自动隐藏 Windows 任务栏后，可选择触底方式。「分区唤出」在中央唤出 Dock，两侧唤出任务栏。「仅唤出 Dock」让整条底边都用于唤出 Dock。按 Win 键可打开开始菜单，任务栏展开期间会暂停 Dock 唤出。\r\n\r\n"
        L"快捷搜索\r\n"
        L"在设置中启用快捷搜索，按 Ctrl + Alt + Space 唤出。输入关键词可同时查找应用和文件。点击右侧图标筛选，再点一次恢复全部结果。用方向键选中结果，按 Enter 打开。\r\n"
        L"要搜索文件，请在「设置 → 快捷搜索」中点击「下载 Everything」，从官网下载安装版或便携版。启动 Everything 后，等待索引完成。\r\n\r\n"
        L"剪贴板历史\r\n"
        L"在剪贴板设置中启用历史并选择目录。复制文本或图片后，按 Ctrl + Alt + V 或点击快捷搜索中的剪贴板图标打开历史。两个快捷键都可在各自的设置页修改。\r\n"
        L"按 Ctrl + F 搜索，可组合使用类型、日期和「只看置顶」筛选。Ctrl + P 切换置顶，F2 展开或收起文本和图片预览。点击「复制」可继续浏览，双击记录或按 Enter 复制并关闭。右键可剪切或删除。关闭功能会暂停录制并保留已有记录。\r\n\r\n"
        L"检查更新\r\n"
        L"Nuvio 启动时自动检查更新，也可在「帮助与关于 → 检查更新」手动检查。当前用户安装版下载更新后，退出并重新打开 Nuvio 即可应用。便携版下载新版后，退出并替换 EXE。",
        L"无法打开：",
        L"私有工作集：", L"总工作集：", L"私有提交量：", L"句柄：",
        L"运行标记表示可切换的窗口，不代表所有后台进程。",
        L"Dock 和多窗口选择菜单使用所选材质，设置窗口使用不透明纯色背景。",
        L"Nuvio - 无法保存固定项", L"Nuvio - 无法添加项目",
        L"Dock 材质", {L"纯色", L"轻磨砂", L"通透玻璃"},
        L"显示器", L"跟随主显示器",
        L"全屏应用时隐藏 Dock",
        L"清空回收站...",
        L"上移", L"下移", L"取消固定",
        L"选中应用可排序或取消固定。",
        L"系统入口，可在 Dock 页调整显示。",
        L"回收站保留在 Dock 右侧。", L"个固定项目", L"回收站",
        L"显示托盘图标",
        L"无法显示托盘图标，请检查 Windows 资源管理器是否正在运行。",
        L"开机自启动",
        L"无法更改开机自启动设置。",
        L"边框不透明度",
        L"触底切换到鼠标所在屏幕",
        L"在屏幕底边短暂停留即可切换；上方显示器用于启动定位，或关闭此功能时固定显示。",
        L"无法启用跨屏切换，鼠标事件注册失败。",
        L"扫描开始菜单", L"重新扫描", L"返回固定列表", L"搜索程序",
        L"正在扫描程序...", L"取消扫描", L"正在停止扫描...", L"已取消扫描。",
        L"扫描失败，请重试。",
        L"未找到可启动的程序，可以选择其他程序目录。",
        L"没有匹配的程序，请尝试其他名称。", L"个程序",
        L"固定到 Dock 左侧", L"已固定", L"固定项已满（34 项），请先取消固定部分项目。",
        L"可按名称或路径搜索，选中程序后直接固定到 Dock 左侧。",
        L"扫描自定义目录...", L"选择要扫描的程序目录",
        L"扫描来源：当前用户及公共开始菜单快捷方式。", L"扫描目录：", L"添加应用..."
    };
    return language == Language::Chinese ? chinese : english;
}
} // namespace dock
