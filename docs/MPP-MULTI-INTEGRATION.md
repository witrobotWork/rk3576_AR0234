# MPP 多路入口对接与 cam0 验证（2026-12-07）

## 根因和改动

`mpp_stream_multi.c::camera_worker()` 原先返回 `-ENOSYS`，`mpp_zero_copy.c` 原先只有独立 `main()`；本次提取 `run_stream()`，通过 `mpp_zero_copy_run(config, stop_requested)` 接入既有 pthread 骨架。
`runtime/streaming/` 四文件已部署到开发板 `/opt/ar0234/`，`mpp_stream_multi` 已编译并完成 cam0 实机验证；原 `ar0234-mpp.service` 已恢复，继续运行原单路 binary。

| 文件 | 改动与原因 | 可能影响 |
| --- | --- | --- |
| `camera_config.h` | 第6行增加time.h，第37行配置表保护宏，让共享头只引入类型 | 多路入口使用6个capture buffers；独立入口仍4个 |
| `mpp_zero_copy.h` | 第6～8行声明信号安装及共享入口 | 多路/独立构建共用接口 |
| `mpp_zero_copy.c` | 第543行run_stream、第643行mpp_zero_copy_run；第49行统一安装信号处理；参数化缓冲/码率/GOP | 仅接受NV12 1080p60；资源按路独立，CPU按整个进程统计 |
| `mpp_stream_multi.c` | 第41行camera_worker调用共享入口；第57行起检查重复设备和监听端点 | SIGINT/SIGTERM停止全部线程；单路失败不强制停止兄弟线程 |
| `docs/ARCH.md` | 新增当前状态并保留历史交接 | 旧章节中空桩/裸流描述以首节为准 |

完整部署差异见 [integration.diff](../validation/2026-12-07/mpp-multi/integration.diff)，含 `/opt/ar0234/` 文件路径与@@行号。
`capture_init()` 仍使用 `REQBUFS(MMAP)→QUERYBUF→EXPBUF→mpp_buffer_import_with_tag()`；`encode_one()` 保留一个输入在途，`network_packet()` 保留采集PTS驱动的MPEG-TS。

## 编译

板端无gcc，本次WSL Ubuntu使用板端MPP头文件和动态库交叉编译；多路及独立入口兼容构建均无警告/错误，命令记录在 [build.txt](../validation/2026-12-07/mpp-multi/build.txt)。

```sh
cd /mnt/d/ksysking/rk3576-preview-20261207/integration-proposal
aarch64-linux-gnu-gcc -std=c11 -O2 -Wall -Wextra -Werror \
  -DMPP_ZERO_COPY_LIBRARY -I../mpp-headers-board \
  mpp_zero_copy.c mpp_stream_multi.c ../librockchip_mpp.board.so \
  -lpthread -o mpp_stream_multi
```

具备编译器及开发头文件的AArch64板端等效命令：

```sh
cd /opt/ar0234
gcc -std=c11 -O2 -Wall -Wextra -Werror -DMPP_ZERO_COPY_LIBRARY \
  -I/usr/include/rockchip mpp_zero_copy.c mpp_stream_multi.c \
  -lrockchip_mpp -lpthread -o mpp_stream_multi
```

`mpp_zero_copy.c` 独立构建需省略 `-DMPP_ZERO_COPY_LIBRARY` 和 `mpp_stream_multi.c`；本次未覆盖原独立binary。

## 单路验证

`ar0234-multi-validation.service` 使用临时unit运行 `mpp_stream_multi`，RuntimeMaxSec=180、KillSignal=SIGINT；约124秒后手动正常停止，未创建持久多路服务。
`ar0234-mpp.service` 停止后等待2秒，重启 `ar0234-color.service` 后等待3秒再启动测试；测试完成以同样等待顺序恢复原服务，避免已有快速重复启流问题。
`ffplay` 使用已有SSH转发 `127.0.0.1:15000→169.254.27.40:5100`，实际画面正常；测试后临时播放器已关闭，原SSH转发保留。

```powershell
& 'D:\miniconda3\envs\paddleocr_gpu\Library\bin\ffplay.exe' -fflags nobuffer -flags low_delay -framedrop tcp://127.0.0.1:15000
```

| cam0 指标 | 本次实测 |
| --- | --- |
| `FINAL` | result=0，7448帧，123.928秒，60.099fps |
| `FINAL cpu_pct` | 完整周期进程平均16.43%，单核100%口径 |
| `summary.json` 稳态53个窗口 | 60.1082fps，CPU均值16.7614%，13.64%～20.40% |
| `capture_errors / seq_gaps / net_resets` | 0 / 0 / 0 |
| `IMPORT` | 6个export_fd与mpp_fd一致，raw_map=NO；原始路径未增加CPU映射/复制或RGA |
| `ffprobe.json` | 完整181帧，1920×1080，60/1，Constrained Baseline，has_b_frames=0 |
| `sha256sum -c preserved.sha256` | 原服务文件与ar0234-preview.sh均OK |

`summary.json` 窗口来自frame2200～7400，包含客户端未连接时间；[metrics.json](../validation/2026-12-07/mpp-multi/metrics.json) 另提供全部窗口与tcp_bytes增长窗口统计，后者含连接边界，不等同于单独的持续推流压测。
`cam0.ts` 是定时TCP采样，最后PES中途截断导致最初ffprobe尾部报错；`cam0-complete-frames.ts` 排除最后未完整PES后，181帧完整解码无错误。两个视频仅留本地，不提交Git。
`16.43% < 20%` 平均CPU通过，但100帧窗口峰值20.40%，严格“每个窗口<20%”未通过；GStreamer 121.5%是历史基线，本次未同场复测。
`mpp_stream_multi` 本轮未重做5分钟ffplay队列或端到端延迟测试，旧单路0.553KB队列均值不可当作本轮实测。
`cam0.log` 性能使用单调时钟；板端墙钟未同步，文档日期采用本次Windows会话日期。

## 第二路接入

`camera_config.h:47-50` 在DTS/驱动、media链路和AIQ确认后填写；保留独立端口5101：

```c
.id = 1, .enable = 1, .name = "cam1",
.device = "/dev/video<实际编号>", .media_device = "/dev/media<实际编号>",
.sensor_entity = "<media-ctl -p 实测实体>",
.isp_resource = "<实测ISP资源组>",
```

`media-ctl -p`、`v4l2-ctl --list-devices` 和每节点 `--get-fmt-video` 用于确认节点；`media_device`/`sensor_entity`/`isp_resource` 目前是交接元数据，worker不会自动建链路或创建AIQ上下文。
`rk3576-core-v1-ar0234-linux.dts` 及需要时的 `mkmultidtb.py` 仍需在SDK配置第二路；相同NV12 1080p60通道的应用侧只改 `camera_config.h` 后重新编译，其他模式当前明确拒绝。
`mpp_zero_copy_run()` 无需按路复制；`max_pending` 仅作边界校验，实际仍one-inflight。

## 恢复与遗留风险

`/opt/ar0234/backup-multi-integration-20261207/` 保留原3文件与applied.diff；[deployed.sha256](../validation/2026-12-07/mpp-multi/deployed.sha256) 记录新4文件和multi binary，`preserved.sha256` 记录原服务/脚本。
`ar0234-mpp.service` 的ExecStart未改，仍运行原单路binary；切换长期多路服务需要单独确认服务覆盖。
`camera_config.h` 的cam1～3未接硬件，双路/四路ISP、DDR、CMA、MPP并发及温升未验证；16.43%×4=65.72%仅为线性CPU预算。
`mpp_stream_multi` 不解决已有快速启停/AIQ恢复问题；启动单次ERR2=0x30000、实物色卡校准仍遗留。
`mpp_zero_copy.c` 的CPU日志为整个进程，未来多路不可按设备行相加；`main()` 按创建顺序join，单路故障的最终退出报告可能等待其他线程。

建议commit：`feat(stream): integrate per-camera MPP zero-copy workers`
