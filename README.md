# IP 切换器

当前版本：`1.0.0`  
版权所有：Copyright © 2026 吴凯 (Wu Kai). All rights reserved.

一个面向 Windows 的 Qt Widgets 小工具，在两种网络配置之间快速切换：

- 外网模式：IPv4 和 DNS 均使用 DHCP 自动获取。
- 内网模式：静态 IPv4 `192.168.11.30/24`，不设置默认网关。
- 连通性测试：对指定 IPv4 地址或主机名执行 4 次异步 Ping。

应用图标的透明 PNG 和 Windows ICO 文件位于 `assets` 目录。修改 PNG 后可运行：

```bat
python tools\create_icon.py
```

## 构建

使用 Qt Creator 打开 `IPSwitcher.pro` 后选择 Windows Desktop Kit 构建即可。

也可以在已配置好编译器环境的命令行中执行：

```bat
qmake IPSwitcher.pro
nmake
```

如果使用 MinGW，请将 `nmake` 换成 `mingw32-make`。

当前开发机也可以直接运行 `build_release.bat`，它使用已安装的
Qt 5.9.9（MSVC 2015 64 位）生成 Release 版本。

程序清单会请求管理员权限，这是 Windows 修改网卡配置所必需的。

## 使用

1. 启动程序并同意管理员权限提示。
2. 选择需要配置的有线或 USB 网卡。
3. 如需修改内网配置，点击“设置内网 IP”，可以设置 IP、子网掩码和默认网关；
   输入 IP 后程序会自动建议掩码，设置会自动保存。
4. 点击“外网连接”或“内网连接”。
5. 在“连通性测试”中输入目标地址或主机名，点击 `Ping` 查看测试结果。

默认网关留空时，内网模式不会生成默认路由；填写网关时，程序会检查网关与
本机 IP 是否处于同一子网。切回外网模式时，IP 地址和 DNS 都会恢复为 DHCP。
