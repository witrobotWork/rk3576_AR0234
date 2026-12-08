# RK3576 / AR0234：MPP 零拷贝编码与多路预接

本文对应 `codex/mpp-multi-review-fixes` 分支，说明当前代码、已验证结果和新摄像头接入步骤。

## 目录

- [1. 项目概述](#1-项目概述)
- [2. 文件说明](#2-文件说明)
- [3. 快速启动](#3-快速启动)
- [4. 接入新摄像头](#4-接入新摄像头)
- [5. 已验证指标](#5-已验证指标)
- [6. 遗留问题](#6-遗留问题)
- [7. 编译方法](#7-编译方法)
- [8. 备份与交接](#8-备份与交接)

## 1. 项目概述

平台为 **RK3576、Linux 6.1、AR0234**；当前传感器使用双 lane MIPI、RAW10、1920×1080、60fps，ISP 输出 `/dev/video11` 的单平面 NV12，每帧有效数据 3,110,400 字节。

数据路径为：

```text
AR0234 → CSI/CIF → ISP NV12
       → V4L2 DMA-buf → MPP H.264 → MPEG-TS → TCP → ffplay
```

`capture_init()` 使用 `REQBUFS(MMAP) → QUERYBUF → EXPBUF` 导出 DMA-buf，再通过 `mpp_buffer_import_with_tag()` 导入 MPP；原始 NV12 不经应用程序 CPU 映射、读取或复制，也不经过 RGA 转换。这里的“零拷贝”限定于原始图像路径，压缩后的 H.264 队列和 TCP 发送仍存在数据复制。

`encode_one()` 使用 H.264 Baseline、8Mbps、GOP=15、无 B 帧及单输入在途；`network_packet()` 在 IDR 前写 PAT/PMT，并根据采集时间戳生成 PTS/PCR。现有单路长测中，进程平均 CPU 从旧 GStreamer 方案的 **121.5%** 降至 **17.35%**，CPU 百分比均以单核 100% 为口径。

`mpp_stream_multi` 已接入真实 `camera_worker()`，cam0 已完成单路验证；cam1～cam3 默认禁用，四路同时运行尚未验证。

## 2. 文件说明

仓库中的当前应用源码位于 `runtime/streaming/`，部署目录为开发板 `/opt/ar0234/`。

| 仓库文件 | 作用 |
| --- | --- |
| [camera_config.h](runtime/streaming/camera_config.h) | 四路配置表：设备节点、分辨率、帧率、码率、缓冲数、绑定地址、端口和 `enable`。同规格新摄像头的应用代码只需修改此文件，无需重写主逻辑；前提是 DTS、驱动、媒体链路、AIQ 和 ISP 资源已配置并验证。 |
| [mpp_zero_copy.h](runtime/streaming/mpp_zero_copy.h) | 声明 `mpp_zero_copy_run()`、信号处理安装及退出状态查询接口。 |
| [mpp_zero_copy.c](runtime/streaming/mpp_zero_copy.c) | 实现 V4L2 DMA-buf 导出、MPP 导入、H.264 编码、MPEG-TS 封装、TCP 发送及资源释放；保留独立命令行 `main()`。 |
| [mpp_stream_multi.c](runtime/streaming/mpp_stream_multi.c) | 遍历已启用配置，每路建立一个 `camera_worker()`，检查重复设备/监听端点，并管理线程退出。 |
| [ar0234-preview.sh](runtime/ar0234-preview.sh) | 保留的旧 GStreamer 推流方案，供回退使用；不读取 `camera_config.h`。 |
| [ar0234-mpp.service](runtime/systemd/ar0234-mpp.service) | 现有单路服务，执行 `/opt/ar0234/mpp_zero_copy`，默认监听 `169.254.27.40:5100`。 |
| [历史单路源码](runtime/mpp/mpp_zero_copy.c) | 原单路实现归档；最新共享接口和审查修复以 `runtime/streaming/` 为准。 |
| [ARCH.md](docs/ARCH.md) | 当前部署状态、历史验证、备份路径和交接记录，阅读时以最新章节为准。 |

`camera_config.h` 当前配置为 cam0=`/dev/video11:5100`；cam1～cam3 的端口为 5101～5103，`enable=0`。`media_device`、`sensor_entity`、`isp_resource` 是接入信息字段，程序不会据此自动建立媒体链路或启动 AIQ。

## 3. 快速启动

以下命令适用于已安装运行文件、摄像头链路和 AIQ 已准备好的开发板。

开发板启动现有单路推流服务：

```sh
systemctl start ar0234-mpp
systemctl status ar0234-mpp --no-pager
```

电脑与开发板网络直通时，在电脑执行：

```powershell
ffplay -fflags nobuffer -flags low_delay -framedrop tcp://169.254.27.40:5100
```

本机已知的 ffplay 完整路径示例：

```powershell
& 'D:\miniconda3\envs\paddleocr_gpu\Library\bin\ffplay.exe' -fflags nobuffer -flags low_delay -framedrop tcp://169.254.27.40:5100
```

若 Windows 的链路本地地址路由冲突，可在一个终端建立 SSH 转发，另一个终端播放；已有同端口转发时直接复用：

```powershell
ssh -o ConnectTimeout=10 -o ExitOnForwardFailure=yes -N -T -b 169.254.27.39 -L 127.0.0.1:15000:169.254.27.40:5100 root@169.254.27.40
ffplay -fflags nobuffer -flags low_delay -framedrop tcp://127.0.0.1:15000
```

`169.254.27.39` 是当前电脑网卡地址示例，实际地址变化后需替换。MPEG-TS 由 ffplay 自动识别，无需强制 `-f h264` 或补写 `setpts`。

开发板查看实时指标：

```sh
journalctl -fu ar0234-mpp | grep METRIC
```

`METRIC` 每 100 帧输出一次帧率、进程 CPU、序号缺口和网络统计；多路版本的 `cpu_scope=process` 表示整个进程，不能把各设备行的 CPU 相加。

`systemctl start ar0234-mpp` 启动的是现有独立单路程序，**不会启动 `mpp_stream_multi`，也不会应用四路配置表**。当前分支没有默认替换该服务的 `ExecStart`。

## 4. 接入新摄像头

以下五步沿用早期 `CAMERA_ONBOARD.md` 的接入顺序，并根据当前共享 worker 和 MPEG-TS 实现更新命令。该早期文件未随本分支归档，其中“worker 未实现”和裸 H.264 播放说明已过时。

### 步骤 1：确认设备节点和媒体链路

先完成新传感器的 DTS/驱动、物理连接及 AIQ 配置，再在开发板执行：

```sh
v4l2-ctl --list-devices
for m in /dev/media*; do media-ctl -d "$m" -p; done
for n in /sys/class/video4linux/*; do printf '%s: ' "$n"; cat "$n/name"; done

# 根据上面枚举结果填写新节点，不能直接照抄 cam0。
CAM1_DEVICE=/dev/video实际编号
v4l2-ctl -d "$CAM1_DEVICE" --get-fmt-video
v4l2-ctl -d "$CAM1_DEVICE" --list-formats-ext
```

确认新节点来自第二颗传感器的独立输入；当前 `/dev/video12` 是同一 `rkisp-vir0` 的 selfpath，不能直接当成第二颗 AR0234。`--list-formats-ext` 不证明 DMA-buf 导出成功，运行时仍需检查 `IMPORT` 日志。

### 步骤 2：修改 camera_config.h

修改 `runtime/streaming/camera_config.h` 第 45 行附近的 cam1 配置，当前 `enable` 在第 47 行；用步骤 1 的实际结果替换占位符：

```c
{
    .id = 1, .enable = 1, .name = "cam1",
    .device = "/dev/video实际编号", .media_device = "/dev/media实际编号",
    .sensor_entity = "实际传感器实体名称", .isp_resource = "实际ISP资源组",
    CAMERA_VIDEO_DEFAULTS,
    .bind_host = "169.254.27.40", .tcp_port = 5101,
},
```

先只验证新路时，将 cam0 的 `enable` 暂时设为 0，cam2/cam3 保持 0；完成独立验证后再启用 cam0+cam1。设备和端口不得重复。

当前 `run_stream()` 只接受 NV12、1920×1080、60/1；不同输出模式需扩展实现并重新验证，不能只修改配置绕过检查。`max_pending` 为将来扩展保留，当前仍为单输入在途。

### 步骤 3：重新交叉编译

在 WSL 执行[编译方法](#7-编译方法)中的多路构建命令，同时编译 `mpp_zero_copy.c` 和 `mpp_stream_multi.c`，输出 `/tmp/ar0234-build/mpp_stream_multi`。

### 步骤 4：备份并部署到开发板

在 WSL 上传至临时位置，部署时先确认没有进程正在运行待替换的 `mpp_stream_multi`：

```sh
scp /tmp/ar0234-build/mpp_stream_multi root@169.254.27.40:/tmp/mpp_stream_multi.new
scp "$AR0234_REPO"/runtime/streaming/{camera_config.h,mpp_zero_copy.h,mpp_zero_copy.c,mpp_stream_multi.c} root@169.254.27.40:/tmp/
```

在开发板备份现有文件后安装；以下备份目录名为本次接入生成，勿复用覆盖历史备份：

```sh
backup_dir="/opt/ar0234/backup-onboard-$(date +%Y%m%d-%H%M%S)"
mkdir "$backup_dir"
cp -a /opt/ar0234/camera_config.h /opt/ar0234/mpp_zero_copy.h \
  /opt/ar0234/mpp_zero_copy.c /opt/ar0234/mpp_stream_multi.c \
  /opt/ar0234/mpp_stream_multi "$backup_dir/"
install -m 0644 /tmp/camera_config.h /tmp/mpp_zero_copy.h \
  /tmp/mpp_zero_copy.c /tmp/mpp_stream_multi.c /opt/ar0234/
install -m 0755 /tmp/mpp_stream_multi.new /opt/ar0234/mpp_stream_multi
```

上述命令不覆盖单路服务或 `/opt/ar0234/mpp_zero_copy`。若多路配置启用 cam0，测试前需停止占用 `/dev/video11` 的原单路采集；若只启用独立 cam1，可保留 cam0 服务，但须先确认共享 ISP/AIQ 资源允许并行。

### 步骤 5：运行并验证

在开发板前台启动多路程序，保留日志：

```sh
/opt/ar0234/mpp_stream_multi 2>&1 | tee /tmp/mpp-multi-onboard.log
```

在电脑播放第二路，并在开发板另一终端查看指标：

```powershell
ffplay -fflags nobuffer -flags low_delay -framedrop tcp://169.254.27.40:5101
```

```sh
grep -E 'FORMAT|IMPORT|ENCODER|METRIC|FINAL|error|timeout' /tmp/mpp-multi-onboard.log
```

先完成 cam1 的 120 帧、600 帧独立观察，再测试 cam0+cam1、客户端断线/慢接收和长时间运行；通过双路前不启用 cam2/cam3。检查 `IMPORT` 的导出/导入 fd、实际编码帧率、`seq_gaps=0` 及图像，不能仅凭 ffplay 显示的帧率元数据验收。

## 5. 已验证指标

下表汇总两次单路测量，不代表同一次测试同时得到全部数值；原始摘要分别为 [单路长测](validation/2026-12-07/mpp-summary.json) 和 [多路入口 cam0 测试](validation/2026-12-07/mpp-multi/summary.json)。

| 指标 | 数值 | 来源与口径 |
| --- | ---: | --- |
| 编码帧率 | 60.108fps | 单路 MPEG-TS 长测；多路入口 cam0 稳态也约 60.108fps |
| CPU 平均 | 17.35% | 单路长测约 360 秒的进程平均值 |
| CPU 峰值 | 20.40% | 多路入口 cam0 测试的 100 帧窗口峰值；单路长测自身峰值为 21.72% |
| ffplay 队列均值 | 0.553KB | 单路长测 9003 个样本；不是端到端延迟 |
| 四路 CPU 预算（线性估算） | 69.41% | 按未四舍五入的单路均值×4；非四路实测 |

旧 GStreamer 的 CPU 基线为 121.5%。多路入口 cam0 另一次实测完成 7448 帧，整体 60.099fps、CPU 平均 16.43%，序号缺口及采集错误均为 0；TCP 字节增长窗口的 CPU 平均为 17.49%。

单路长测 ffplay 队列峰值为 164KB，不能宣称队列始终低于 50KB；两次测试均有 CPU 窗口超过 20%。审查修复版已通过严格编译和错误/退出路径测试，尚未重新进行真实摄像头长测，不能把旧实测数值视为修复版回归结果。

## 6. 遗留问题

- **启动单次 `ERR2=0x30000`**：已有测试中后续稳定采集未受影响；根因尚未确定，待供应商确认当前 RK3576 CSI host 的错误位定义与传感器时序。未屏蔽错误日志。
- **色卡校准未完成**：当前白平衡为经验值，未完成实物 Macbeth/ColorChecker 24 色卡的 CCM/DeltaE 校准。
- **四路并发未实测**：cam1～cam3 硬件待接入，ISP/AIQ、DDR、CMA、MPP 总吞吐和温升需逐路验证，69.41% 不代表四路容量保证。
- **快速重复启流仍有风险**：当前程序不自动配置 AIQ 或修复已有启停时序问题；避免多个采集进程争用同一节点。
- **退出等待口径**：`pthread_timedjoin_np()` 在退出阶段每线程最多等待约 5 秒；四路按顺序等待最坏约 20 秒，不是全进程共用 5 秒截止时间。

## 7. 编译方法

开发板没有安装 GCC；以下在 **WSL Ubuntu** 中执行，使用 `aarch64-linux-gnu-gcc` 和从同一开发板取得的 MPP 头文件、动态库。工具链及 MPP 依赖不包含在仓库内。

本机路径对应 Windows 仓库 `D:\ksysking\rk3576_AR0234` 和已取得的板端依赖目录；在其他电脑上替换这两个环境变量：

```sh
export AR0234_REPO=/mnt/d/ksysking/rk3576_AR0234
export AR0234_DEPS=/mnt/d/ksysking/rk3576-preview-20261207
mkdir -p /tmp/ar0234-build

aarch64-linux-gnu-gcc -std=c11 -O2 -Wall -Wextra -Werror \
  -DMPP_ZERO_COPY_LIBRARY \
  -I"$AR0234_DEPS/mpp-headers-board" \
  "$AR0234_REPO/runtime/streaming/mpp_zero_copy.c" \
  "$AR0234_REPO/runtime/streaming/mpp_stream_multi.c" \
  "$AR0234_DEPS/librockchip_mpp.board.so" -lpthread \
  -o /tmp/ar0234-build/mpp_stream_multi

file /tmp/ar0234-build/mpp_stream_multi
```

`file` 应显示 `ELF 64-bit`、`ARM aarch64`。显式链接板端 `.so` 可避免误用 WSL 的 x86_64 库；该路径不要求复制动态库到运行目录，板端仍使用已安装的 MPP 库。

需要构建当前源码的独立单路程序时，去掉 `MPP_ZERO_COPY_LIBRARY` 和多路入口文件：

```sh
aarch64-linux-gnu-gcc -std=c11 -O2 -Wall -Wextra -Werror \
  -I"$AR0234_DEPS/mpp-headers-board" \
  "$AR0234_REPO/runtime/streaming/mpp_zero_copy.c" \
  "$AR0234_DEPS/librockchip_mpp.board.so" -lpthread \
  -o /tmp/ar0234-build/mpp_zero_copy
```

独立单路程序通过 `-d /dev/video11 -H 169.254.27.40 -p 5100` 指定设备与监听地址，不读取四路配置表；当前独立入口仍使用 4 个采集缓冲，多路配置默认使用 6 个。

## 8. 备份与交接

开发板 `/opt/ar0234/backup-review-fixes-20261207/` 保存审查修复前的 `mpp_zero_copy.c`、`mpp_stream_multi.c`、`mpp_zero_copy.h`、`mpp_stream_multi`，以及 `review-fixes.diff`；备份目录不会随 Git 推送上传。

后续修改与部署记录见 [ARCH.md](docs/ARCH.md)、[多路对接说明](docs/MPP-MULTI-INTEGRATION.md)、[单路基线](docs/MPP-ZERO-COPY.md) 和 [部署说明](docs/INSTALL.md)。原始 NV12 路径、服务覆盖和新摄像头资源分配应分别验证，保留旧 GStreamer 回退文件。
