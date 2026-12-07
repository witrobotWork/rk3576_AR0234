# MPP DMA-buf 单路预览

本文记录 `runtime/mpp/mpp_zero_copy.c` 的历史单路基线，保留供原服务构建和回退参考。
最新多路对接及审查修复代码位于 `runtime/streaming/`；`camera_worker()` 已实现，当前验证和备份位置以 [多路对接记录](MPP-MULTI-INTEGRATION.md) 与 [ARCH.md](ARCH.md) 首节为准。下文“多路统一 worker 尚未实现”仅描述历史单路提交。

## 结论

`runtime/mpp/mpp_zero_copy.c` 已在 RK3576 / AR0234、1920×1080、60fps 环境完成单路实测。V4L2 导出的 DMA-buf 通过 `mpp_buffer_import_with_tag()` 直接交给 MPP；程序不映射、不读取、也不复制 NV12 原始帧。编码后的 H.264 会复制到有界网络队列，并由 `network_packet()` 封装为带 PTS/PCR 的 MPEG-TS。

与原 GStreamer 管道的观测结果相比：

| 项目 | GStreamer 旧方案 | MPP DMA-buf 方案 |
|---|---:|---:|
| CPU | 121.5% | 17.35% 平均值 |
| 编码帧率 | 60fps | 60.108fps |
| ffplay 队列 | 133KB 平均值 | 0.553KB 平均值 |
| 原始 NV12 CPU 复制 | 有 | 无 |
| 四路 CPU 预算 | 约486% | 约69.41%，仅按单路线性估算 |

CPU降低约85.7%，按整数表述约86%。四路数值不是四路实测结果；当前提交只实现单路。

## 数据路径

1. `capture_init()` 对 `/dev/video11` 请求4个 V4L2 MMAP缓冲区，通过 `VIDIOC_EXPBUF` 导出 DMA-buf fd。
2. `mpp_buffer_import_with_tag()` 将导出的 fd 注册为 `MPP_BUFFER_TYPE_EXT_DMA`。
3. `encode_one()` 把对应 `MppBuffer` 交给 MPP，等待完整编码包后才重新 `VIDIOC_QBUF`。
4. `network_packet()` 在 IDR 前写 PAT/PMT，为每帧写 PES PTS，并从采集时间戳生成 PCR。
5. 网络线程只复制压缩数据；慢客户端会触发有界队列清空和下一帧 IDR 请求，不阻塞采集线程。

## 构建

需要 AArch64 交叉编译器，以及与开发板匹配的 Rockchip MPP 头文件和库。实测构建命令为：

```sh
aarch64-linux-gnu-gcc -O2 -std=c11 -Wall -Wextra -Werror \
  -o mpp_zero_copy runtime/mpp/mpp_zero_copy.c \
  -I/path/to/rockchip-mpp/include \
  -L/path/to/rockchip-mpp/lib -lrockchip_mpp -lpthread
```

开发板没有安装 gcc；本次使用 WSL 中的 `aarch64-linux-gnu-gcc` 和从同一开发板取回的 MPP ABI进行交叉编译。仓库不提交板端 `.so` 或生成的二进制。

## 部署与播放

文件映射和服务启停见 [INSTALL.md](INSTALL.md)。默认服务监听板端 `169.254.27.40:5100`。在本机建立 SSH 端口转发后：

```powershell
ffplay -fflags nobuffer -flags low_delay -framedrop tcp://127.0.0.1:15000
```

## 验证边界

- MPEG-TS样本包含181帧、13个 IDR；每个 IDR 前均有 PAT/PMT，CRC和连续计数通过。
- PTS与PCR严格递增，PTS固定领先PCR 100ms；按PTS计算为60.1077fps。
- 超过5分钟的9003个 ffplay 队列样本平均0.5527KB，最后一分钟平均0.0150KB；峰值164KB，23个样本达到或超过50KB，因此不能声称队列始终低于50KB。
- 约360秒进程平均CPU为17.35%；100帧统计窗口峰值21.72%，18个窗口达到或超过20%，因此不能声称CPU始终低于20%。
- 采集序号缺口和网络队列重置均为0。

机器可读摘要见 [validation/2026-12-07/mpp-summary.json](../validation/2026-12-07/mpp-summary.json)。

## 遗留事项

- 每次启流仍可能出现一次 `MIPI_CSI2 ERR2:0x30000`；本改动没有修改驱动、V4L2缓冲逻辑或 MPP 导入逻辑来掩盖该问题。
- 色卡、CCM、DeltaE及完整画质标定尚未完成。
- `ar0234-mpp.service` 未默认 enable，部署者应先备份板端现有文件并验证回退路径。
- 多路统一 worker 尚未实现，四路CPU预算只是线性估算。
