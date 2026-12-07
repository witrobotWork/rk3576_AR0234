# RK3576 / DECXIN-3478V1 AR0234

RK3576 Linux 6.1 单路 AR0234 工程归档：1920×1080 RAW10 双 lane 驱动、CAM0 设备树、ISP39/AIQ 基础配置、SDK 集成补丁、启流时序排查与三次重启验证。

> **状态：可采集并已验证单路MPP预览，尚未完成最终验收。** 2026-12-06 恢复内核 `6.1.118 #6` 后，三次重启各完成 600 帧且序号连续；2026-12-07 另行完成单路 MPP DMA-buf 编码与 MPEG-TS 播放验证。每次启流仍有一次 `MIPI_CSI2 ERR2:0x30000`。没有实物色卡，白平衡为经验值，未完成 CCM/DeltaE 校准。

## 实测配置与结果

| 项目 | 已验证值或边界 |
|---|---|
| 平台 | RK3576，Ubuntu 24.04，Linux 6.1.118，ISP39 |
| 传感器 | DECXIN-3478V1 / onsemi AR0234，I2C4 `0x10`，芯片 ID `0x0A56` |
| 接口 | CAM0，双 MIPI lane，RAW10，GRBG，模组自带 24MHz 时钟 |
| 输出 | 1920×1080，实际约 60.11 fps（375000/6239） |
| 链路频率 | `link_freq=450MHz`，DDR 速率 900Mbps/lane；不要把 450MHz 误写为 450Mbps |
| ISP | 回读模式 `rdbk_auto=Y`；NV12，单帧 3,110,400 字节 |
| RAW | 单帧 2,764,800 字节；stride 2560，需按本 BSP 打包格式解码 |
| 重启回归 | 三次独立 boot_id，各 600 帧、序号 0～599、零跳变 |
| 稳态样本 | #8 诊断内核干净启动完成 600+600+3600 帧；之后已回退到 #6 |
| ERR2 | 每次启流出现一次 `0x30000`，未解决；三次重启的“错误消失”验收均不通过 |
| 色彩 | 手动 R/Gr/Gb/B=`1.2/1/1/1.5`，仅当前光照下的经验基线 |
| MPP预览 | 单路1080p60，CPU平均17.35%，ffplay队列平均0.553KB |

三次重启的机器可读结果见 [summary.json](validation/2026-12-06/reboot-validation/summary.json)，完整边界见 [验证记录](validation/2026-12-06/RESULTS.md)。

## MPP 多路入口增量（2026-12-07）

`runtime/streaming/mpp_stream_multi.c::camera_worker()` 已接入 `mpp_zero_copy_run()`；cam0实测7448帧、60.099fps、进程平均CPU16.43%，100帧窗口峰值20.40%。`ar0234-mpp.service` 仍运行原单路binary，cam1～3禁用且未做并发验证；相同NV12 1080p60通道的应用侧使用 `camera_config.h` 配置，DTS/AIQ/ISP资源仍需实机确认。

完整记录见 [MPP多路对接](docs/MPP-MULTI-INTEGRATION.md)、[交接文档](docs/ARCH.md) 和 [验证证据](validation/2026-12-07/mpp-multi/summary.json)；ERR2与色卡校准状态未变。

## 目录结构

```text
driver/                     最后恢复并验证的 AR0234 驱动
device-tree/                CAM0 AR0234 dtsi 与独立板级 dts
config/                     SDK/内核配置、经验白平衡
runtime/                    AIQ、单路MPP预览、回退脚本及 systemd 服务
iq/                         ISP39 未标定工程配置
patches/applied/            SDK 完整集成补丁、历史修改 diff
patches/experiments-reverted/ 已撤回的诊断补丁，仅供复现实验
scripts/                    增量内核构建入口
tools/                      IQ 基线生成、FIT 重打包与归档校验
docs/                       构建、部署、硬件、改动、ERR2、色卡说明
reference/                  原始驱动基线与 SDK 来源提交号
validation/                 2026-12-06采集验证和2026-12-07 MPP摘要
LICENSES/                   原文件声明引用的许可证文本
```

目录参考同组织的 [ar0234-aura-dual-camera-validation](https://github.com/witrobotWork/ar0234-aura-dual-camera-validation) 与 [DECXIN-3478V1](https://github.com/witrobotWork/DECXIN-3478V1)。本仓库针对 RK3576，不能直接套用 Aura/RV1126B 或 RDK X5 的驱动、IQ、lane 配置。

## 已保留的修改

- `ar0234_enum_frame_interval()` 接受 CIF 的零字段模式查询并回填分辨率，解决 RAW dummy buffer 尺寸为零。
- `ar0234_ioctl()` / compat ioctl 支持 `RKMODULE_SET_QUICK_STREAM`，供 CIF 恢复流程使用。
- `ar0234_s_power()` 提前运行完整厂家初始化并待机，`ar0234_s_stream()` 正式启流；减少初始化短流暴露给接收器。
- `ar0234_init_controls()` 提供 HBLANK=800，VBLANK 包含 5 行周期开销；报告约 60.11fps 的曝光时序，硬件 VTS 仍为 `0x0448`。
- 专用 AR0234 DTS/SDK 变体；原默认 IMX415 板型不切换为 AR0234。
- AIQ 监听 ISP 开停事件，重建上下文；保存基础曝光和手动白平衡。详情见 [修改清单](docs/CHANGES.md)。

增加等待、CSI reset 后移、LP 极性/迟滞等试验未消除 ERR2，相关诊断代码已撤回，没有留在 `driver/ar0234.c` 中，也没有屏蔽错误日志。

## 构建与本地检查

依赖完整厂家 RK3576 SDK；本仓库不是完整 SDK，不包含 rootfs、boot/update 镜像或工具链。

```sh
python3 tools/verify_archive.py
sha256sum -c MANIFEST.sha256
# 在匹配的干净 SDK 中先检查 patches/applied/0001、0002，再按 docs/BUILD.md 应用。
export SDK_ROOT=/path/to/rk3576/sdk-work
sh scripts/build-kernel.sh
```

`build-kernel.sh` 只执行增量 Image 构建，不安装、烧录或重启。SDK 基线、首次 defconfig 与厂家打包命令见 [BUILD.md](docs/BUILD.md)。

## 板端运行与验证

`/dev/video11` 是本次设备的 ISP NV12 节点；更换固件后先用 `media-ctl -p` 和 `v4l2-ctl --list-devices` 确认节点。

```sh
systemctl is-active ar0234-readback.service ar0234-color.service
cat /sys/module/video_rkisp/parameters/rdbk_auto
cat /opt/ar0234/color-settings.json
timeout -s INT -k 2 20 v4l2-ctl -d /dev/video11 \
  --set-fmt-video=width=1920,height=1080,pixelformat=NV12 \
  --stream-mmap=4 --stream-count=600 --stream-to=/dev/null --verbose
```

运行文件的备份、安装路径和 AIQ 服务冲突处理见 [INSTALL.md](docs/INSTALL.md)。首次初始化约 1 秒；不要热解绑 sensor/DPHY，也不要跨 stream-off 用 `/dev/mem` 读 CSI 寄存器，已发生过 notifier 残留与总线硬锁。

## 单路MPP DMA-buf预览

`runtime/mpp/mpp_zero_copy.c` 将V4L2导出的 DMA-buf 直接导入 MPP，不在CPU侧读取或复制 NV12；编码输出封装为带采集时间戳 PTS/PCR 的 MPEG-TS。与原 GStreamer 管道相比，实测CPU从121.5%降至平均17.35%，ffplay队列从平均133KB降至0.553KB，编码保持60.108fps。

完整数据路径、构建命令、严格阈值未全部通过的说明及四路估算边界见 [MPP DMA-buf单路预览](docs/MPP-ZERO-COPY.md)。

## 画质样例

下图是同一场景的经验白平衡对照，**不是色卡标定对比**。

![经验白平衡前后对照](docs/images/color-comparison.jpg)

[COLOR-CHECKER.md](docs/COLOR-CHECKER.md) 列出后续实物 24 色卡拍摄要求；当前没有实拍色卡或拟合矩阵。

## 重要文档

- [硬件、寄存器与媒体链路](docs/HARDWARE.md)
- [SDK 构建与补丁应用](docs/BUILD.md)
- [部署、启动与回退](docs/INSTALL.md)
- [文件、函数及影响清单](docs/CHANGES.md)
- [ERR2 完整排查报告](docs/ERR2-INVESTIGATION.md)
- [三次重启和实验验证](validation/2026-12-06/RESULTS.md)
- [MPP DMA-buf单路预览](docs/MPP-ZERO-COPY.md)
- [镜像与录像哈希、归档范围](reference/ARTIFACTS.md)
- [来源和许可边界](THIRD_PARTY_NOTICES.md)

## 遗留事项

需要 RK3576 当前 CSI host 的 ERR2 bit16/17 定义与 AR0234 模组 LP→HS 时序资料，必要时测量物理波形；旧 SoC 的 ERR_CONTROL 表只能作为线索。ISP 在线模式的 FS/FE 问题、色卡 AWB/CCM、LSC、增益曲线和长时间稳定性验收也未完成。
