# 发布 Nuvio

## 生成 Windows 10 / 11 x64 发布文件

打包需要 Visual Studio C++ 桌面工作负载和 .NET 10 x64 运行时或 SDK。默认更新源为 `maple0814/Nuvio`，可通过 `-Repository` 指定其他公开仓库。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\package.ps1
```

脚本读取 `CMakeLists.txt` 的版本和 `docs/releases/v<版本>.md`，对下载的固定版本 Velopack SDK 和打包工具校验 SHA-256，再构建、执行 CTest 并打包。`out/releases/v<版本>/` 包含便携版 EXE、MSI、完整更新包、更新清单和 CI 校验用的 `SHA256SUMS.txt`。更新源编入安装版，运行时无需 GitHub 令牌。

便携版使用 `portable` 构建预设，配置文件位于 EXE 旁边的 `WinDockData`。MSI 首次安装时可在「准备安装」页查看并浏览安装目录。当前用户默认安装到 `%LOCALAPPDATA%\Nuvio`，所有用户默认安装到 `%ProgramFiles%\Nuvio`。选择其他文件夹时自动补上 `Nuvio` 子目录，已选中同名目录时直接使用。从 0.3.4 及之后的 MSI 安装包升级时，同一安装范围内沿用已登记的目录。安装版配置目录为 `%LOCALAPPDATA%\WinDock`。Velopack 包 ID 和更新渠道继续使用 `WinDockApp` 和 `win-x64`。

Windows Installer 使用已缓存的旧 MSI 卸载旧版。0.3.3 及之前的 MSI 会递归清理安装目录，因此打包脚本会拦截这些 MSI 的覆盖升级。应用内更新保留原有的 MSI 注册信息，保护规则仍适用。打包验证时，用安装目录内的非安装器文件和 `ClipboardHistory\history.jsonl` 检查应用内更新及新 MSI 的卸载是否保留数据。

## 发布稳定版

1. 提高 `CMakeLists.txt` 中的三段式版本号，并新增同版本的 `docs/releases/v<版本>.md`。
2. 将变更合入 `main`。可在 GitHub Actions 的 **Windows** 工作流手动运行打包测试并下载 `nuvio-win-x64` 构建产物。
3. 为已合入的提交推送匹配的 `v` 标签。每个版本使用新标签。

```powershell
git tag -a v0.3.1 -m 'Nuvio 0.3.1'
git push origin v0.3.1
```

GitHub Actions 构建、测试并校验发布文件。版本页提供 MSI、便携 EXE 和 GitHub 按标签生成的源码归档。更新包和清单上传至固定的 `nuvio-updates` Release，安装版从该地址获取更新。工作流使用 GitHub 自动提供的 `GITHUB_TOKEN`。

发布后，检查版本页的便携 EXE、MSI 和源码归档，以及 `nuvio-updates` 中的更新清单。单独启动便携版，确认在 EXE 旁生成 `WinDockData`。从上一个公开稳定版为当前用户安装后，在「设置 → 帮助与关于」检查更新。显示下载完成后，退出并重新打开 Nuvio，确认版本号和已有固定项。
