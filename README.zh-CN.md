# Soltstlan

[English](README.md) · 简体中文

Soltstlan 是一款基于 Apollo 和 Sunshine 的 Windows 串流主机软件。你可以在可信局域网内用 [Moonlight](https://moonlight-stream.org/) 或 [Artemis](https://github.com/ClassicOldSong/moonlight-android) 玩电脑游戏、访问 Windows 桌面。它既可以直接串流当前屏幕，也可以在本地用电视玩，开始串流时自动切换到另一块显示输出。

[下载版本](https://github.com/elyska-oss/Soltstlan/releases) · [Windows 构建指南](docs/building-windows.md) · [配置参考](docs/configuration.md) · [更新记录](CHANGELOG.md)

**开发状态**　目前主要面向 Windows x64，首个稳定版尚未发布。请查看各版本的发布说明，确认已验证的客户端和硬件组合。仓库中保留了从 Apollo 继承的历史标签，下载安装包时请认准 Soltstlan 的发布页面。

## 在 Windows 上开始使用

准备一台运行 Windows x64 的电脑，确保有活动显示器、可用的显卡驱动，并将客户端连接到同一可信局域网。串流声音需要可用的音频输出设备。硬件编码取决于显卡和驱动，也可以使用软件编码。

1. 在 [Soltstlan 发布页](https://github.com/elyska-oss/Soltstlan/releases) 下载 Windows x64 安装包。若暂无安装包，可按[构建指南](docs/building-windows.md)自行编译。安装前请停止占用相同端口的其他串流主机程序。
2. 使用默认的 **Soltstlan** 安装目录。首次安装时，勾选 **Launch on Startup** 会立即启动服务并设置开机自启。若选择手动启动，登录 Windows 后从开始菜单打开 **Soltstlan**。
3. 在主机上访问 [https://127.0.0.1:47990](https://127.0.0.1:47990)，创建独立的管理员账号和密码。首次启动时，主机会生成本地证书。
4. 在 Moonlight 或 Artemis 中添加这台电脑。在主机管理页面打开 **PIN 码配对**，核对请求设备的地址，再输入该设备显示的 PIN 码。
5. 授予**启动应用**权限，以便启动和停止程序。按需单独授予键盘、鼠标等输入权限。最后在客户端打开 **Desktop**，检查画面、声音和操作是否正常。

**只与可信设备配对。** 新设备默认可以列出应用、观看已有会话。开放剪贴板或服务器命令前，请先查看[设备权限表](docs/security-hardening.md#permission-matrix)。建议保留本机管理和加密串流默认设置，关闭 UPnP，避免将端口映射到公网。

## 选择显示方式和控制设备

| 使用场景 | 设置方法 |
| --- | --- |
| 单显示器 | 直接串流当前 Windows 桌面。本地屏幕和远程客户端共享同一个会话。 |
| 电视与 HDMI 或 DisplayPort 显卡欺骗器 | 同时接好两路输出，在 Windows 中设置仅在电视上显示。打开**首页 → 电视与 Dummy plug → 设置屏幕**，测试切换。确认电视画面恢复正常后，在 15 秒内保存。请先阅读[设置与恢复指南](docs/physical-display-switching.md)，尤其是仅使用电视出声时。 |
| 键盘、鼠标、触摸或手写笔 | 分别为每台客户端授予相应权限。直接接在主机上的手柄仍可使用。 |
| 远程手柄或虚拟桌面 | 标准安装包不含虚拟手柄或虚拟显示驱动。详见[可选组件说明](docs/building-windows.md#drivers-and-other-binary-inputs)。 |

## 升级与维护

Windows 服务名为 `SoltstlanService`，配置和配对数据保存在 `%ProgramFiles%\Soltstlan\soltstlan-config`。升级默认保留服务的启动方式。卸载后，配置、凭据和共享驱动仍会保留。

从 Alpha 版升级后，请在用过的每个浏览器配置文件中重新打开原来的管理地址，以清除旧版保存的登录凭据。若已更换地址或禁用站点存储，请手动清除原站点数据。分享日志或转交电脑前，请检查[浏览器数据和日志副本](docs/security-hardening.md#administrator-privacy)。

请在升级前备份配置。从其他串流主机迁移时，请先检查[局域网与防火墙设置](docs/security-hardening.md)，并参考[手动迁移清单](docs/building-windows.md#optional-migration)。Soltstlan 不会自动导入其他主机的凭据。

## 开发与反馈

以下技术文档以英文维护。

- [架构](docs/architecture.md)和[构建与测试](docs/building-windows.md)
- [贡献指南](CONTRIBUTING.md)、[安全问题报告](SECURITY.md)和[上游同步](docs/upstream.md)
- [版本发布流程](docs/releasing.md)和[第三方依赖](docs/third-party.md)

## 许可证与致谢

[Sunshine](https://github.com/SunshineStream/Sunshine) → [Apollo](https://github.com/ClassicOldSong/Apollo) → [Soltstlan](https://github.com/elyska-oss/Soltstlan)

感谢 LizardByte、ClassicOldSong、Sunshine 和 Apollo 的贡献者，以及各依赖项目的维护者。Soltstlan 使用 [GPL-3.0-only](LICENSE) 许可证。第三方声明见 [NOTICE](NOTICE)，源代码和 Git 历史中保留了原作者署名。
