# RK3576 / ISP39 标定工具与连接记录

归档日期：2026-12-08。实际芯片为 **RK3576**；会话中的本地目录 `rk3567_ISP`、`rk_3567_isp` 是用户指定的目录名称，不代表另一款芯片。

**本次已验证 Tuner 工具链的基础使用与协议通信，未完成 AR0234 实拍标定。**
可以据此部署标定工具和复现连接；不能把默认 IQ 或离线测试副本当成 AR0234 的校准参数。

## 1. 软件和资料

大文件使用 Git LFS，浏览 GitHub 文件页时应下载原始文件，不能将 LFS 指针文本当成压缩包。

| 文件 | 用途 | 本次验证边界 |
|---|---|---|
| [windows/RKISP_Tuner_v3.5.5_Test.rar](windows/RKISP_Tuner_v3.5.5_Test.rar) | Windows 64 位 Tuner 测试版 | 实际启动成功；包含 RK3576 AIQ v6.0x30.4 的默认 IQ 和 UI 模板；完成加载、保存、重新加载及联机连接 |
| [docs/Rockchip_IQ_Tools_Guide_ISP33_ISP35_ISP39_CN_v3.0.7.pdf](docs/Rockchip_IQ_Tools_Guide_ISP33_ISP35_ISP39_CN_v3.0.7.pdf) | 中文工具和标定指南 | 已查阅 PC 配置、IQ 导入/保存、ToolServer 使用章节 |
| [docs/Rockchip_IQ_Tools_Guide_ISP33_ISP39_EN_v3.0.2.pdf](docs/Rockchip_IQ_Tools_Guide_ISP33_ISP39_EN_v3.0.2.pdf) | 英文参考指南 | 已下载并校验，版本早于上述中文指南 |
| [charts/RockChip-NoiseChart.rar](charts/RockChip-NoiseChart.rar) | 噪声标定图 | 压缩包可列出 `RockChip-NoiseChart.png`；未进行实拍噪声标定 |
| [linux/rkaiq_tool_server-V2.3.3-aarch64](linux/rkaiq_tool_server-V2.3.3-aarch64) | 官方 ISP39/RK3576/Linux 目录的板端程序 | ELF ARM64，已下载并校验；本次没有执行或覆盖板上程序 |
| [linux/rkaiq_tool_server-board-20240429-aarch64](linux/rkaiq_tool_server-board-20240429-aarch64) | 从本次开发板 `/usr/bin/rkaiq_tool_server` 取回的准确副本 | 本次 Get AIQ Version / Connect 成功使用的程序；仅证明当前板端环境兼容 |
| [sources/khadas-camera-engine-rkaiq-88679424.tar.gz](sources/khadas-camera-engine-rkaiq-88679424.tar.gz) | 公开源码参考快照 | AIQ v6.0x8.0，包含服务源码和 ISP39 参考 IQ；比本地 SDK 旧，不作为 v6.0x30.4 替代品 |
| [examples/offline_test_RK3576_v6.0x30.4.json](examples/offline_test_RK3576_v6.0x30.4.json) | Tuner 另存的离线回读测试副本 | JSON 解析成功，保留 normal/day、normal/night、hdr/day；不是相机标定结果 |

来源、大小、版本和 SHA-256 见 [ASSETS.json](ASSETS.json) 与 [SHA256SUMS](SHA256SUMS)。校验值为本地内容校验，并非发布方签名。

官方二进制和文档来源：`ftp://ftp.rock-chips.com/ISP39/`，其 `Doc/` 与 `RK3576/Linux/` 子目录。账号凭据不存入本仓库。较早笔记中的 v3.3.7 不是此次实际下载版本；此次 FTP 提供的是 **v3.5.5 Test**。

公开源码来源：[khadas/external_camera_engine_rkaiq](https://github.com/khadas/external_camera_engine_rkaiq)，分支 `khadas-edges-6.1.y-v1.1.1_20240920`，提交 `88679424c1d225bcad699e84759a57108de6c8be`。

## 2. 下载本归档

```sh
git lfs install
git clone --branch codex/isp39-calibration-toolkit https://github.com/witrobotWork/rk3576_AR0234.git
cd rk3576_AR0234
git lfs pull
cd calibration/isp39
sha256sum -c SHA256SUMS
```

私有仓库需要已有的 GitHub 访问权限。Windows 可用 Git Bash 执行上述校验命令，或用 PowerShell `Get-FileHash -Algorithm SHA256` 核对单个文件。

## 3. 版本匹配

- 开发板：RK3576，Ubuntu 24.04.5，Linux 6.1.118，ARM64，ISP39。
- SDK 与板端 `librkaiq.so`：均实际查到 **AIQ v6.0x30.4**；SDK 头文件发布日期为 2025-05-26。
- PC Tuner：v3.5.5 Test；平台选 **RK3576**，版本选 **v6.0x30.4/v6.0x30.5**。
- 不要仅因新版本号更大就替换 AIQ 库，也不要选 RK3576B、RV1126B 或 RK3588 的模板。
- 本次联机使用板上原有 `/usr/bin/rkaiq_tool_server`，启动日志编译标识为 `20240429_153335`，已按 `rkaiq_tool_server-board-20240429-aarch64` 原样保存；不是上表下载的 V2.3.3 文件。两者不能混写为同一个已验证程序。该副本不是完整运行环境，仍依赖板端已有服务、共享库与配置。

## 4. Windows 离线测试

1. 将 Tuner 解压到可写目录，运行 `RKISP_Tuner.exe`。该程序 manifest 声明 `requireAdministrator`，本次由用户手动确认管理员启动。
2. 选择 RK3576 和 v6.0x30.4/v6.0x30.5，点击 `Start IQ Tuning`；离线使用不要求点击 `Get AIQ Version` 或 `Connect`。
3. 取消 `Auto Write`，通过 `File > Open...` 打开解压目录中的 `config/RK3576/defaultIQ_RK3576_v6.0x30.4.json`。
4. 选择 normal/day。出现 `Different Member List` 不等于加载失败：左侧列出 IQ 缺失字段，右侧列出多余或更名字段。本次默认 IQ 是稀疏模板，确有缺失字段。
5. `File > Save As...` 时，为本次完整场景测试勾选模块列表的 `all`，另存副本；保存窗口明确提示未选参数会从目标场景移除。
6. 重新打开保存副本，检查模块列表。本次已出现 BLC 等页面并成功回读。

本次已确认保存副本补齐了 BLC/BayerTNR 的 `opMode/en/bypass/stAuto/stMan` 等字段。**没有完成 UI 参数从 0 改到 1 后再次保存的验证**；BLC 输入框曾灰显，保存副本中 BLC `en=0`。不能把灰显原因直接认定为“必须连接摄像头”，也不能宣称 BLC 数值编辑测试已通过。

默认模板、字段补齐和 JSON 语法正确都不代表曝光、黑电平、色彩或噪声参数已经针对 AR0234 校准。

## 5. 板端服务和网络连接

以下 IP 仅是本次实验拓扑，换机器时先确认实际地址：

| 设备 | 地址 |
|---|---|
| Windows 有线网卡 | 169.254.27.39 |
| RK3576 开发板 | 169.254.27.40 |
| Ubuntu 编译虚拟机 | 192.168.98.128 |

登录开发板的实际成功命令（密码由交互输入，不写入文档）：

```powershell
ssh -b 169.254.27.39 root@169.254.27.40
```

先检查已有服务，避免重复启动：

```sh
ps -ef | grep '[r]kaiq'
ss -lntp | grep 5543
```

本次使用原有程序直接启动，无需先替换库、停掉现有 3A 服务或修改设备树：

```sh
/usr/bin/rkaiq_tool_server
```

保持这个终端运行。此次原有程序的 `--help` 曾触发段错误，而无参数启动成功；这不是所有版本的通用行为。

启动成功时可观察到：

```text
ToolServer using socket node /tmp/UNIX.domain0
ToolServer connect AIQ success, path=/tmp/UNIX.domain0
0.0.0.0:5543 LISTEN
```

本次后台测试实例的日志在 `/tmp/rkaiq-tuner-test-09KRkd.log`，PID 当时为 17046；PID 和临时文件都不是固定部署配置，重启后须重新确认。

### 默认连接超时的临时绕行方式

本次 Windows 普通 TCP 连接超时，但绑定本机 `169.254.27.39` 后连通。系统路由显示有线接口可达，尚未定位未绑定连接失败的最终原因，不能断言是防火墙、代理或路由中的某一个。

使用仅监听本机回环地址的 SSH 转发：

```powershell
ssh -b 169.254.27.39 -o ExitOnForwardFailure=yes -o ServerAliveInterval=30 -N -L 127.0.0.1:5543:127.0.0.1:5543 root@169.254.27.40
```

保持此命令运行，然后在 Tuner 中设置：

```text
Platform: RK3576
AIQ Version: v6.0x30.4/v6.0x30.5
IP Address: 127.0.0.1
```

依次测试 `Get AIQ Version` 和 `Connect`。本次用户确认两项成功，板端同时记录收发请求并显示 TCP ESTABLISHED。
这里的 127.0.0.1 只有在 SSH 转发存在时才指向板端；不能脱离转发单独使用。关闭转发终端可结束隧道，板子重启也会使连接失效。

## 6. 能力边界和下一步

| 功能 | 2026-12-08 状态 |
|---|---|
| PC 程序启动、平台/AIQ 选择 | 已验证 |
| IQ 加载、模块页面、另存和重新加载 | 已验证 |
| 单参数 UI 修改后另存 | 未完成 |
| 板端 ToolServer 到 AIQ 通信 | 已验证 |
| Get AIQ Version、Connect | 已验证，经 SSH 转发 |
| 直接 IP 连接不经转发 | 本次超时，原因待查 |
| 下载的 V2.3.3 板端程序 | 未运行验证 |
| AR0234 识别、预览、RAW 抓图和标定 | 本次未验证 |

本次检查时 AR0234 未成功绑定，Media 拓扑没有 Sensor 实体，日志有 `get remote sensor failed` / `linked_sensor: 0`；不能据此判断 AR0234 硬件损坏。此状态与仓库 2026-12-06 的历史出帧记录是不同时间的观察，不覆盖历史验证结论。

后续给开发板断电，接好匹配接口的 AR0234，再上电确认 I2C 驱动绑定、完整媒体链路和实际出帧。恢复服务和 SSH 转发后测试预览、RAW 采集，最后按指南进行 BLC、LSC、AWB、CCM、NR 等标定。

正式标定需要真实模组参数及对应 RAW 数据；不要使用本文离线测试副本覆盖仓库已有工程 IQ 或板端生产参数。

## 7. 来源和许可

这些官方软件是可获取的二进制，不代表 Windows Tuner 开源。公开源码快照与二进制遵循各自原始许可和供应商条件，本分支不重新授权它们。仓库保持原有私有访问范围，组织外再分发前应确认权限。见根目录 [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)。

本归档不含登录密码、GitHub 凭据、FTP 账号密码、完整会话记录、完整 SDK 或系统镜像。
