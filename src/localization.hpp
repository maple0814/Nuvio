#pragma once

namespace dock {
enum class Language : int { English = 0, Chinese = 1 };

struct UiStrings {
    const wchar_t* settingsTitle;
    const wchar_t* pageNames[9];
    const wchar_t* sizeLabel;
    const wchar_t* opacityLabel;
    const wchar_t* radiusLabel;
    const wchar_t* colorLabel;
    const wchar_t* languageLabel;
    const wchar_t* autoHideLabel;
    const wchar_t* hideTaskbarLabel;
    const wchar_t* hideTaskbarHint;
    const wchar_t* systemItemsLabel;
    const wchar_t* showSettingsLabel;
    const wchar_t* showDesktopLabel;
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
        {L"Dock", L"Appearance", L"Background", L"Language", L"Help & about", L"Behavior", L"Pinned apps", L"Quick Search", L"Clipboard"},
        L"Icon size", L"Shelf opacity", L"Corner radius", L"Background color", L"Display language",
        L"Automatically hide Dock",
        L"Automatically hide Windows taskbar", L"Windows restores it when Nuvio closes.",
        L"System items", L"Show Settings", L"Show Desktop",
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
        L"Settings > Pinned apps > Add apps lets you scan Start menu shortcuts or a folder you choose, then pin results to the Dock left. You can also drag apps, shortcuts, files, or folders onto the Dock. Use a .lnk shortcut for launch arguments or a working folder.\r\n\r\n"
        L"Drag a running app into the left section to pin it. Drag pinned icons to reorder; drag out to unpin; Escape cancels. Manage their order in Settings > Pinned apps. Behavior settings let you choose the display and fullscreen behavior.\r\n\r\n"
        L"Click an icon to open or switch to its app. Hold Shift while clicking, or choose Launch new instance, to request another instance.\r\n\r\n"
        L"Right-click a running app and choose Close app windows. The app may ask you to save work; Nuvio does not force-terminate the process.\r\n\r\n"
        L"Settings and Show Desktop stay at the far left, followed by your pinned items, running unpinned apps, and Recycle Bin on the right. Choose which system items to show in the Dock page.\r\n\r\n"
        L"Show Desktop minimizes application windows. Clicking it again leaves them minimized. File Explorer opens your folders; drag any folder onto the Dock to pin it separately.\r\n\r\n"
        L"Settings > Behavior > Show tray icon controls Nuvio's notification icon. Click it to open Settings; right-click for the menu and Quit Nuvio. Windows may place it in the hidden-icons area. Hiding it leaves Dock controls available.\r\n\r\n"
        L"Settings > Appearance > Border opacity adjusts the outline independently: 0% hides it, 100% fully shows it. Drag to preview; release to save. Reset appearance restores the original 76% outline.\r\n\r\n"
        L"Settings > Behavior > Move Dock to the display at the pointer's bottom edge is enabled by default. Pause at a display's bottom edge to reveal Dock there. The selected display is used at startup or when this option is off. Switching pauses during dragging and menus and respects fullscreen avoidance.\r\n\r\n"
        L"Keep in Dock pins a running app. Remove from Dock only removes its pin and does not close it. Use Settings to adjust appearance, language, auto-hide behavior, and system items.",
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
        {L"Dock", L"外观", L"背景", L"语言", L"帮助与关于", L"行为", L"固定应用", L"快捷搜索", L"剪贴板"},
        L"图标大小", L"底板不透明度", L"圆角半径", L"背景颜色", L"界面语言",
        L"自动隐藏 Dock",
        L"自动隐藏 Windows 任务栏", L"退出 Nuvio 后会恢复原来的任务栏状态。",
        L"系统入口", L"显示系统设置", L"显示回到桌面",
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
        L"在“设置 > 固定应用 > 添加应用”中选择扫描开始菜单或自定义目录，选中结果即可固定到 Dock 左侧。也可直接拖入应用、快捷方式、文件或文件夹；启动参数与工作目录可通过 .lnk 快捷方式指定。\r\n\r\n"
        L"将中间的运行应用拖到左侧可固定，已有固定图标可拖动排序、拖离取消固定，按 Esc 取消。也可在设置的“固定应用”页管理顺序。行为页可选择显示器和全屏避让。\r\n\r\n"
        L"单击图标可打开应用或切换到已有窗口。按住 Shift 单击，或选择“启动新实例”，可请求应用再启动一个实例。\r\n\r\n"
        L"右键点击正在运行的应用并选择“关闭应用窗口”。应用可能提示保存工作；Nuvio 不会强制结束进程。\r\n\r\n"
        L"系统设置和回到桌面固定在最左侧，后面依次是你固定的项目、中间未固定的运行应用，以及最右侧的回收站。两个系统入口都可以在 Dock 页面中单独显示或隐藏。\r\n\r\n"
        L"点击“回到桌面”会最小化应用窗口，再次点击仍保持最小化。File Explorer 用于浏览文件夹，也可将任意文件夹拖入 Dock 单独固定。\r\n\r\n"
        L"在设置的“行为”页可切换“显示托盘图标”。单击 Nuvio 托盘图标打开设置，右键可打开菜单并退出。Windows 可能将图标放入任务栏的隐藏图标区域；关闭托盘图标后仍可通过 Dock 操作。\r\n\r\n"
        L"在设置的“外观”页可单独调整“边框不透明度”：0% 隐藏边框，100% 完全显示。拖动时即时预览，松开后保存；恢复外观默认值会将边框恢复为原来的 76%。\r\n\r\n"
        L"设置的“行为”页默认开启“触底切换到鼠标所在屏幕”。鼠标在任一屏幕底边短暂停留，Dock 就会移到该屏幕并显示；上方选择的显示器用于启动定位，关闭此开关后恢复固定显示。拖动或打开菜单时暂停切换，并遵循全屏避让设置。\r\n\r\n"
        L"“固定到 Dock”可保留运行中的应用图标；“从 Dock 移除”只取消固定，不会关闭应用。外观、语言、自动隐藏和系统入口都可在“设置”中调整。",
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
