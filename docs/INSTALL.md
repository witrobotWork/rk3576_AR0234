# 运行配置与回退

仅适用于已经装好匹配内核、DTB、ISP39 AIQ v6.0x30.4 的同类开发板。先阅读 [来源与许可](../THIRD_PARTY_NOTICES.md)。以下是重现说明，本仓库上传不会执行安装或烧录。

## 运行文件

| 仓库文件 | 板端路径 |
|---|---|
| `runtime/ar0234_aiq.py` | `/opt/ar0234/ar0234_aiq.py` |
| `iq/ar0234_uncalibrated.json` | `/opt/ar0234/ar0234_uncalibrated.json` |
| `config/color-settings.json` | `/opt/ar0234/color-settings.json` |
| `runtime/systemd/ar0234-readback.service` | `/etc/systemd/system/ar0234-readback.service` |
| `runtime/systemd/ar0234-color.service` | `/etc/systemd/system/ar0234-color.service` |
| `runtime/mpp/mpp_zero_copy.c` | `/opt/ar0234/mpp_zero_copy.c` |
| 交叉编译生成的 `mpp_zero_copy` | `/opt/ar0234/mpp_zero_copy` |
| `runtime/ar0234-preview.sh` | `/opt/ar0234/ar0234-preview.sh` |
| `runtime/ar0234-mpp-fallback.sh` | `/opt/ar0234/ar0234-mpp-fallback.sh` |
| `runtime/systemd/ar0234-mpp.service` | `/etc/systemd/system/ar0234-mpp.service` |
| `runtime/systemd/ar0234-mpp-fallback.service` | `/etc/systemd/system/ar0234-mpp-fallback.service` |

安装前在板端备份已存在的 `/opt/ar0234`、两个 systemd 单元，以及原 3A 服务 enable/active 状态。不要覆盖没有备份的 IQ 或启动配置。

已备份并安装上述文件后，管理员可执行：

```sh
systemctl disable --now rkaiq_3A.service
systemctl daemon-reload
systemctl enable --now ar0234-readback.service ar0234-color.service
```

先确认实际的旧 3A 服务名；本次 `rkaiq_3A.service` 原为 enabled，归档时已 disabled。不要同时运行两个控制同一 ISP params 节点的 AIQ 服务。`ar0234-color.service` 等待 ISP 开流事件，输出 `AR0234_AIQ_WAITING` 不等于故障；采集后应有 `AR0234_AIQ_READY`。

```sh
systemctl is-active ar0234-readback.service ar0234-color.service
journalctl -b -u ar0234-color.service --no-pager
cat /sys/module/video_rkisp/parameters/rdbk_auto
cat /sys/module/ar0234/parameters/init_before_stream
cat /sys/module/ar0234/parameters/mode_select_stream
cat /opt/ar0234/color-settings.json
```

本次预期 active/active、Y/Y/N、WB `[1.2,1,1,1.5]`。已撤回参数 `stream_on_delay_us`、`dphy_lp_profile`、`ar0234_receiver_after_dphy` 不应存在。不要为了静默报错而修改 IRQ mask 或过滤 ERR2。

## MPP预览服务

先按 [MPP-ZERO-COPY.md](MPP-ZERO-COPY.md) 使用匹配的MPP头文件和库完成交叉编译，再复制二进制与上述运行文件。`ar0234-mpp.service` 默认监听 `169.254.27.40:5100`，与旧的 `ar0234-preview.service` 冲突；异常退出时 `ar0234-mpp-fallback.service` 尝试恢复旧的5000端口预览。

```sh
systemctl daemon-reload
systemctl start ar0234-mpp.service
systemctl is-active ar0234-mpp.service
journalctl -u ar0234-mpp.service --no-pager
```

新服务未默认 enable。验证失败时先停止它，再运行 `/opt/ar0234/ar0234-mpp-fallback.sh`；不要在两个服务同时占用 `/dev/video11` 时继续测试。

## 回退原则

先停止本工程服务，再恢复事先保存的运行文件及 enable/active 状态。只有原来确实使用厂家 3A 服务时才重新启用它；不能把其他传感器的 IQ 当作 AR0234 的恢复文件。

boot 回退必须核对板型、分区标签、完整备份及哈希；本仓库不提供自动刷写脚本。2026-12-06 诊断最后回退的 `boot-timing.img` 哈希见 [ARTIFACTS.md](../reference/ARTIFACTS.md)。它不是完整 `update.img`，不等于新机器的通用出厂镜像。

## 当前色彩限制

手动 WB 仅当前场景经验值；`iq/ar0234_uncalibrated.json` 显式关闭不匹配的 LSC/CCM/3DLUT 等校准，并固定未标定的模拟增益映射。暗场能力、不同色温和镜头阴影均未验收。旧 `rk_aiq_uapi2_setMCcCoef()` 在本SDK实现不支持，不能仅调用此 API 声称 CCM 已生效。
