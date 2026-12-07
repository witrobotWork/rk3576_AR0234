# 硬件与媒体链路

本次为 RK3576 单路 CAM0，DECXIN-3478V1 AR0234，I2C4 `0x10`，双 lane、RAW10、1920×1080。模组自带 24MHz 晶振；现场确认 pins 5/6 为 NC、板端 pin22 的 R31 未装，因此 DTS 不请求 reset、pwdn 或 xvclk。此结论只适用于本次模组/接线，不能泛化到所有 AR0234 模组。

`device-tree/rk3576-core-v1-ar0234-linux.dts` 先包含厂家 `rk3576-core-v1-linux.dts`，再包含 AR0234 覆盖片段。`rk3576-core-dphy0-ar0234.dtsi` 禁用原 IMX415、重连端点并声明 `data-lanes=<1 2>` 与 450MHz link frequency。

本驱动通过 `ar0234_get_fmt()`/`enum_frame_size()` 报告尺寸，不依赖一个新增的 `hactive/vactive` DTS 属性。寄存器窗口与接收器格式必须共同确认。

| 寄存器/接口 | 本次值 |
|---|---|
| ID `0x3000` | `0x0A56` |
| X start/end `0x3004/0x3008` | `0x0008/0x0787`，1920 列 |
| Y start/end `0x3002/0x3006` | `0x0044/0x047B`，1080 行 |
| VTS `0x300A` | `0x0448` |
| 行长 `0x300C` | 厂家表 `0x02A9`，回读 `0x02A8`；报告等效2720像素周期 |
| `0x31AC` / `0x31AE` | `0x0A0A` RAW10 / `0x0202` 双 lane |
| `0x301A` | `0x2058` 待机，`0x205C` 采集 |
| 帧率 | 180MHz / (2720 × 1101) ≈ 60.1058fps |

本次媒体链路：AR0234 → csi2-dphy0（Samsung DCPHY）→ mipi0-csi2 → CIF → ISP39 回读 → NV12。本次 `/dev/media0` 为 CIF，`/dev/media1` 为 ISP；`/dev/video0` RAW、`/dev/video11` NV12、`/dev/v4l-subdev2` sensor。编号不是跨固件 ABI。

```sh
v4l2-ctl --list-devices
media-ctl -p -d /dev/media0
media-ctl -p -d /dev/media1
v4l2-ctl -d /dev/video0 --get-fmt-video
v4l2-ctl -d /dev/video11 --get-fmt-video
```

预期两端 sensor/DPHY 格式均为 `SGRBG10_1X10/1920x1080`。RAW 每行 2560 字节，其中前2400字节是本BSP连续小端10bit数据，后160字节填充；不能直接当作16位裸像素或标准5字节4像素布局解码。

CSI host 基址 `0x27c80000`，ERR2 offset `0x24`。禁止在时钟已关时读寄存器；本次跨 stream-off 的用户态 `/dev/mem` 采样曾导致硬锁。ftrace 记录的是软件动作，不是 GPIO/MCLK 的真实模拟波形。
