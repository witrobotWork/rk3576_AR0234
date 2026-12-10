# RK3576 / AR0234 ISP39 调试配置（2026-12-10）

本目录归档本次已部署的 `normal/day` 启动 IQ、启动覆盖配置、在线只读校验器及两张预览效果图。目标平台为 RK3576 / ISP39 / AIQ v6.0x30.4。请先核对平台、AIQ 版本和现有服务布局，再在匹配设备上使用；这不是通用 IQ，也不是全场景标定结果。

## 本次验证结果

- 启动 IQ：`ar0234_boot_final_20261210.json`。
- AE 固定约 10 ms，Sensor 增益 1×、ISP 增益 1.50×，实测约 9.98844 ms、60.1058 fps，50 Hz 抗闪开启。
- BLC 手动四通道 167、offset 0；WB 手动 1.48/1/1/1.90。
- Gamma、CCM、DRC 和 CP 使用本次确认的启动参数；CP Auto 静态饱和度 140，CCM 不是色卡标定结果。
- 最终参数部署后，相机服务链重启，启动校验器的 41 项检查全部通过；1920×1080 预览正常，ISP ErrCnt 为 0。
- 这是相机服务链重启验证，未做整板断电冷启动。首次整板冷启动仍需现场确认。

## 文件与板端路径

| 本目录文件 | 板端目标路径 |
|---|---|
| `ar0234_boot_final_20261210.json` | `/opt/ar0234/ar0234_boot_final_20261210.json` |
| `expected-profile-final.json` | `/opt/ar0234/startup/expected-profile-final.json` |
| `verify-profile-final.py` | `/opt/ar0234/startup/verify-profile-final.py` |
| `verify-profile.py` | `/opt/ar0234/startup/verify-profile.py`（校验器依赖） |
| `30-color-final-profile.conf` | `/etc/systemd/system/ar0234-color.service.d/30-final-profile.conf` |
| `30-verify-final-profile.conf` | `/etc/systemd/system/ar0234-profile-verify.service.d/30-final-profile.conf` |

两个 systemd drop-in 依赖目标设备上已有的 AIQ 程序、预览服务、ToolServer、基础校验服务和 `/opt/ar0234` 目录结构。本目录不包含或替换这些基础组件。

## 检查

校验器只读查询 AIQ，不会写相机参数。部署时按现有服务顺序启动：`ar0234-color` → 等待 AIQ WAITING → `ar0234-tuner-preview` → 等待 READY → `ar0234-tuner-toolserver` → `ar0234-profile-verify`。

在板端检查 `last-verified.json` 中的 `profile_id`、`boot_id` 和 `all_passed`，并确认视频帧正常、ISP 错误计数为 0。板端系统日期可能不准，判断最近启动请使用 `boot_id` 和服务状态。

## 已知问题及边界

- 调试中 RKISP Tuner 曾异常退出、连接短暂中断；连接无响应的一次情况是把 RTSP 预览 URL 填入了 Tuner 的 IP Address 栏。Tuner 调参连接使用转发地址 `127.0.0.1`，RTSP URL 仅用于预览。按键/模式切换未必有弹窗反馈，应结合输出日志及 Read 回读判断；不要盲目重复写入。
- 效果图来自不同取景，供阶段性观感参考，不构成同场景量化 A/B 对照。
- 只验证 `normal/day` 当前工作点；其他场景、增益和光照条件需另行测试。固定曝光不随环境亮度自动调整。
- 当前配置保留回退基础，但本目录没有回退脚本。不要把文件直接覆盖到其他平台或基础 IQ。

## 效果图

![预览阶段效果（宽景）](images/ar0234-final-stage-wide.png)

![预览阶段效果（近景）](images/ar0234-final-stage-close.png)
