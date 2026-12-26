# RDP Dot for Windows

用一个小巧的悬浮按钮，替换 Windows 远程桌面全屏时的顶部连接栏。

A tiny floating button that replaces the top connection bar in Windows Remote Desktop.

![浅色和深色模式下，悬浮按钮收起和展开时的样子](docs/preview.png)

[下载 RdpDot.exe · Windows x64](https://github.com/RatmmmhSquishyRat/rdp-dot/releases/latest/download/RdpDot.exe) · [版本说明与 SHA-256 校验值](https://github.com/RatmmmhSquishyRat/rdp-dot/releases/latest)

下载后双击即可使用，无需安装或管理员权限。程序未做代码签名。也可以按下方说明从源码构建。

**Quick start** — Run `RdpDot.exe` on your local PC and open the built-in Windows Remote Desktop client (`mstsc.exe`) full screen on one monitor. Drag the dot to move it. Click for **Minimize** and **Restore Down**. Right-click to exit and restore the connection bar. If the program was forcibly closed, run `RdpDot.exe --stop` to recover the bar.

## 使用

在本地电脑启动 `RdpDot.exe`，然后让 Windows 自带的远程桌面连接（`mstsc.exe`）在一台显示器上全屏显示。按钮只出现在前台的全屏会话中。切走或退出全屏时，原生连接栏恢复原有行为。

- **单击**展开两个按钮。左边最小化，右边切回窗口。再次单击小圆点或移开鼠标即可收起。
- **拖动**到顺手的位置。按钮向空间更大的一侧展开，圆点保持原位。中间的缝隙可以点到远程桌面。
- **右键单击**退出 RDP Dot 并恢复原生连接栏。

## 从源码构建与安装

在 Windows x64 上安装 Visual Studio Build Tools，勾选“使用 C++ 的桌面开发”和 Windows SDK。在源码目录打开 PowerShell。

```powershell
.\install.ps1
```

脚本先编译并运行检查，再安装到当前用户的 `%LOCALAPPDATA%\Programs\RdpDot` 并启动。更新时运行同一条命令，原版程序会保存在安装目录的 `RdpDot.previous`。程序不会设置开机自启，下次登录后可双击 `RdpDot.exe` 启动。

如需只编译和检查，运行 `.\build.ps1 -Check`。生成的 `build\RdpDot.exe` 可以单独运行。请先退出其他位置启动的副本。运行 `.\build.ps1 -Check -Analyze -Preview` 可一并做 MSVC 静态分析并重新绘制上方预览图。测试使用独立的隐藏窗口，无需连接远程电脑。

## 还原和移除

如果找不到按钮，或程序被强制结束后原生栏仍不可用，请在程序所在目录打开 PowerShell，运行以下命令。用脚本安装的用户也可双击安装目录里的 `Restore connection bar.lnk`。

```powershell
.\RdpDot.exe --stop
```

命令会退出同一路径启动的实例，并清理 RDP Dot 留下的隐藏标记。原生栏若启用了自动隐藏，恢复后将鼠标移到屏幕顶部即可显示。退出后可删除下载的程序或脚本创建的安装目录，再删除 `%LOCALAPPDATA%\RdpDot`。

## 范围与隐私

- 已在 Windows 11 x64、`mstsc.exe` 10.0.26100.9949、175% 缩放下实测。此时圆点直径为 32 像素，展开后为 121 × 38 像素。100% 缩放下圆点直径为 20 像素。
- 仅支持系统自带客户端的单屏全屏会话。跨屏全屏、Windows App 和第三方客户端不在支持范围内。其他系统和客户端版本尚未实测。
- 程序会检查本地客户端的路径、窗口归属及工具栏按钮布局。Windows 更新可能改变这些内部控件。无法识别时保留原栏，按钮命令超时后恢复原栏。
- 程序不联网，不读取远程桌面凭据、连接文件或屏幕内容。它只在 `%LOCALAPPDATA%\RdpDot\position.ini` 中保存圆点的相对坐标，读取本地系统主题来配色。
