# 参与 Nuvio

欢迎报告问题、提出建议和提交修复。报告问题时请提供 Nuvio 版本（设置 → 帮助与关于）、Windows 版本、复现步骤和预期结果。涉及显示的问题请附上显示器数量、分辨率和缩放比例。公开日志或截图前请移除用户名、私有路径等信息。[GitHub Issues](https://github.com/maple0814/Nuvio/issues)

1. Fork 仓库，从 `main` 创建分支。
2. 安装 Visual Studio 的「使用 C++ 的桌面开发」工作负载，在项目目录运行 `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1`。
3. 提交聚焦于单一问题的 Pull Request。描述改动及验证结果。涉及 Dock 或设置界面时，附上截图或手动验证步骤。

构建、测试和交互验证方式见 [README](README.md)。打包与发布流程见 [发布指南](docs/RELEASING.md)。贡献适用仓库的 [GPL-3.0 许可证](LICENSE)。
