# RDP Dot for Windows

用一个小巧的悬浮按钮，替换 Windows 远程桌面全屏时的顶部连接栏。

A tiny floating button that replaces the top connection bar in Windows Remote Desktop.

![浅色和深色模式。上排从四格到一格及未知，下排是悬停时的两个按钮和 TCP 延迟示例](docs/preview.png)

[下载 RdpDot.exe · Windows x64](https://github.com/RatmmmhSquishyRat/rdp-dot/releases/latest/download/RdpDot.exe) · [版本说明与 SHA-256 校验值](https://github.com/RatmmmhSquishyRat/rdp-dot/releases/latest)

下载后双击即可使用，无需安装或管理员权限。程序未做代码签名。更新便携版时，先右键单击圆点退出旧版，再替换并运行 `RdpDot.exe`。圆点位置会保留。

**Quick start** — Run `RdpDot.exe` on your local PC and open the built-in Windows Remote Desktop client (`mstsc.exe`) full screen on one monitor. The dot shows the client's connection rating. Hover for **Minimize**, **Restore Down** and the last smoothed TCP round-trip time. A dash means unavailable. Drag to move the dot. Right-click it to exit and restore the connection bar. If the program was forcibly closed, run `RdpDot.exe --stop` to recover the bar.

When you minimize a full-screen session or switch to another app, both the dot and the native connection bar stay hidden. The dot returns when you switch back to full screen.

## 使用

在本地电脑启动 `RdpDot.exe`，然后让 Windows 自带的远程桌面连接（`mstsc.exe`）在一台显示器上全屏显示。切到其他应用或最小化时，圆点和原生连接栏都会隐藏，回到全屏会话后圆点重新出现。切回窗口模式或退出插件后，原生连接栏恢复原有行为。

- **看信号格**。亮起的格数与远程桌面原生连接栏一致。三、四格为绿色，两格为琥珀色，一格为红色。短横线表示暂时没有可用的评级。
- **悬停**约 150 毫秒展开。左按钮最小化，右按钮切回窗口。外侧的 `TCP 42 ms` 是延迟示例，点击读数不会执行操作。移开鼠标后自动收起。
- **拖动**到顺手的位置。按钮向空间更大的一侧展开，圆点保持原位。中间的缝隙可以点到远程桌面。
- **右键单击圆点**退出 RDP Dot 并恢复原生连接栏。

信号格约每秒更新一次。只有展开且有足够空间时才读取 Windows 记录的 [TCP 平滑往返时间](https://learn.microsoft.com/en-us/windows/win32/api/tcpestats/ns-tcpestats-tcp_estats_fine_rtt_rod_v0)。TCP 空闲时可能保留上次的数值。远程桌面也可能用 UDP 传输画面，不能用这个数值推断画面延迟。无法唯一确定 TCP 连接或系统未提供统计时，显示 `TCP —`。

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

- 已在 Windows 11 x64、`mstsc.exe` 10.0.26100.9949、175% 缩放下实测。此时圆点直径为 32 像素，含读数的展开区域为 247 × 38 像素。100% 缩放下圆点直径为 20 像素。
- 仅支持系统自带客户端的单屏全屏会话。跨屏全屏、Windows App 和第三方客户端不在支持范围内。其他系统和客户端版本尚未实测。
- 程序会检查本地客户端的路径、窗口归属及工具栏按钮布局。Windows 更新可能改变这些内部控件。无法识别时保留原栏，按钮命令超时后恢复原栏。
- 程序从本机原生工具栏读取评级图标，按当前客户端进程筛选 Windows 的 IPv4 和 IPv6 TCP 连接表。它不发送探测包，不开启额外统计，不记录连接地址或读数，不读取凭据、连接文件或屏幕内容。它只在 `%LOCALAPPDATA%\RdpDot\position.ini` 中保存圆点的相对坐标，读取本地系统主题来配色。
