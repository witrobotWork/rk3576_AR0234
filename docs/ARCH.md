# RK3576 / AR0234 四路预接架构与交接

## 审查修复备份（2026-12-07）

`/opt/ar0234/backup-review-fixes-20261207/` 保存本轮修复前的 `mpp_zero_copy.c`、`mpp_stream_multi.c`、`mpp_zero_copy.h`、`mpp_stream_multi` 可执行文件，以及本轮 `review-fixes.diff`。
`encode_one()` 已区分MPP错误与空包超时，`cleanup()` 使用直接ioctl；`pthread_timedjoin_np()` 在退出阶段限制每个worker等待5秒，正常推流不因5秒超时被停止。
`mpp_stream_multi` 已重编译并部署；原 `ar0234-mpp.service` 未重启，仍运行原单路可执行文件。本轮验证包括严格编译、编码错误/空包分支测试和worker退出超时测试，未重新执行真实摄像头推流回归。

## 最新状态：多路线程与零拷贝入口已对接（2026-12-07）

`mpp_stream_multi.c:41 camera_worker()` 已调用 `mpp_zero_copy.c:643 mpp_zero_copy_run()`；共享入口在 `mpp_zero_copy.h:7` 声明，独立 `main()` 通过 `MPP_ZERO_COPY_LIBRARY` 条件编译保留。
`camera_config.h:40` 启用cam0 `/dev/video11`、TCP `169.254.27.40:5100`；第47/54/61行cam1/cam2/cam3仍enable=0。下面历史章节中“camera_worker仍为空桩”已过时，以本节为准。
`capture_init()` 保留REQBUFS(MMAP)→QUERYBUF→EXPBUF→MPP导入，cam0使用6个buffer；独立入口仍4个。`encode_one()` 仍为one-inflight，不使用RGA转换。

| `/opt/ar0234/validation-multi-20261207/cam0.log` | 实测结果 |
| --- | --- |
| `FINAL` | result=0，7448帧，123.928秒，60.099fps |
| `FINAL cpu_pct` | 全采集周期进程平均16.43%，单核100%口径 |
| `summary.json` 稳态53窗口 | 60.1082fps；CPU均值16.7614%，13.64%～20.40% |
| `metrics.json` TCP字节增长34窗口（Git归档） | 60.1075fps；CPU均值17.4918%，包含连接边界窗口 |
| `capture_errors / seq_gaps / net_resets` | 0 / 0 / 0 |
| `IMPORT` | 6个export_fd与mpp_fd一致，raw_map=NO |
| `ffprobe` | 完整181帧，1920×1080，60/1，Constrained Baseline，无B帧 |

`summary.json` 包含客户端未连接时间，16.43%为整个采集周期的CPU均值；100帧窗口峰值20.40%意味着“每个窗口CPU<20%”未通过。
`cam0.ts` 定时TCP采样尾部截断PES；`cam0-complete-frames.ts` 只排除最后未完整PES后，181帧完整解码无错误。本轮未重做5分钟队列/端到端延迟测试。
`ar0234-multi-validation.service` 临时测试已停止，原 `ar0234-mpp.service` 已恢复active，继续运行原单路binary；未覆盖服务定义或原 `/opt/ar0234/mpp_zero_copy` binary。
`/opt/ar0234/backup-multi-integration-20261207/` 保留原3个源码和applied.diff；四个对接源码及新 `/opt/ar0234/mpp_stream_multi` 已部署，旧 `ar0234-preview.sh` 未改。
`camera_config.h:47-50` 是第二路应用侧配置入口；DTS/驱动/media链路/AIQ确认后填device、media_device、sensor_entity、isp_resource，置enable=1，端口5101。相同NV12 1080p60通道不需改worker；其他模式当前明确拒绝。
`media_device`、`sensor_entity`、`isp_resource` 目前是交接元数据，worker不会自动建链路或创建AIQ上下文。`max_pending` 仅做边界校验，实际保留one-inflight。
`camera_config.h` 的cam1～3硬件及ISP/DDR/CMA/MPP并发、温升尚未验证；16.43%×4=65.72%仅线性CPU预算；CPU日志为整个进程，未来多路不可按设备行相加。
`ERR2=0x30000` 根因和实物色卡校准仍未解决；本次不修改驱动、设备树或色彩参数，也不解决已有快速启停/AIQ恢复问题。
`gcc -std=c11 -O2 -Wall -Wextra -Werror -DMPP_ZERO_COPY_LIBRARY -I/usr/include/rockchip mpp_zero_copy.c mpp_stream_multi.c -lrockchip_mpp -lpthread -o mpp_stream_multi` 为具备编译器的板端等效命令；本次板端无gcc，实际用WSL AArch64编译器和板端MPP头文件/库构建，多路及独立兼容构建通过。
`docs/MPP-MULTI-INTEGRATION.md` 与 `validation/2026-12-07/mpp-multi/` 在Git归档保存报告、完整diff、哈希和测量记录；建议commit为 `feat(stream): integrate per-camera MPP zero-copy workers`。

---

## 最新状态：MPEG-TS封装与长测（2026-12-07）

`/opt/ar0234/mpp_zero_copy.c` 的 `network_packet()` 已改为MPEG-TS/H.264输出；`ar0234-mpp.service` 当前active，仍监听169.254.27.40:5100。以下历史章节中的“裸H264”“需要setpts”不再是当前运行状态，以本节及MPEGTS_REPORT.md为准。
`network_packet()` 每个IDR前写PAT/PMT，每帧写PTS PES、PCR；PTS/PCR从V4L2采集timestamp减首帧timestamp后转换为90kHz，不使用date/CLOCK_REALTIME/当前系统时间生成视频时间轴。PCR为采集相对时间，PTS固定比PCR超前100ms。
`ts_crc()` 与 `ts_table()` 生成PAT/PMT和CRC，视频PID=0x101、PMT PID=0x100；编码后分段memcpy仅复制压缩数据。`queue_buffer()`、`capture_init()`、`encoder_init()`、`cleanup()` 与已验证裸流版源码逐段一致，未修改V4L2或MPP导入流程。
`mpp-mpegts.diff` 是相对原始裸流源码的完整138行diff，使用板端文件路径和@@行号；本地原始源码mpp_zero_copy.raw-v1.c的SHA256与之前记录564ff0...一致，非凭记忆重写基线。

### 实测与验收结论

| 项目 | GStreamer旧方案（历史基线） | MPP零拷贝MPEG-TS最终版 |
| --- | --- | --- |
| CPU（单核100%） | 121.5% | 360.25秒平均17.3519%；100帧窗口12.98%～21.72%，217个窗口中18个达到/超过20% |
| 编码帧率 | 60fps | 217个窗口调和平均60.1078fps，窗口60.033～60.194fps |
| ffplay队列 | 平均133KB | 前5分钟9003条有效样本平均0.5527KB、最大164KB；23条达到/超过50KB |
| 原始NV12 CPU零拷贝 | 否 | 是，既有EXPBUF/MPP FD证据及本次原始路径源码一致性检查 |
| 四路CPU预算 | 约486% | 单路平均×4约69.41%，仅线性预算，非四路实测 |

`final-monitor-summary.json` 确认观察360.25秒内PID不变、sequence缺口0、net_resets=0；`mpegts-final-queue-summary.json` 的前5分钟为299.99秒日志时钟跨度，队列最后1分钟平均0.015KB，未出现裸流版的持续积压。
`mpegts-final-protocol-check.json` 来自最终binary的真实网络抓取：181帧PES、13个IDR，每个IDR前PAT/PMT存在，CRC/连续计数通过，PTS/PCR单调，按PTS计算60.10775fps；末尾56字节是不完整TCP采样包尾，未作为完整188字节TS包解析。
`ffprobe` 识别mpegts、H264 Constrained Baseline、1920x1080、无B帧；`ffplay` 使用原要求的nobuffer/low_delay/framedrop选项，无setpts、无genpts，实际画面正常。
`ffprobe` 实测部分IDR压缩包约166KB，对应短暂的大包队列；“队列一直低于50KB”和“每个CPU窗口都低于20%”的严格条件未通过，不能将均值低于阈值写成完全达标。
`MPEGTS_REPORT.md` 明确区分封装/时序通过与上述峰值未达标；端到端显示延迟仍未实测，vq不是总延迟。

### 当前播放与文件

```powershell
# 已建立此转发，不要重复绑定15000；此次15000转到新MPP端口5100。
ssh -o ConnectTimeout=10 -o ExitOnForwardFailure=yes -o ServerAliveInterval=15 -N -T -b 169.254.27.39 -L 127.0.0.1:15000:169.254.27.40:5100 root@169.254.27.40
& 'D:\miniconda3\envs\paddleocr_gpu\Library\bin\ffplay.exe' -fflags nobuffer -flags low_delay -framedrop tcp://127.0.0.1:15000
```

`ar0234-mpp.service` 未覆盖，SHA256仍为0922a3ff69ae1819dac10563cd2d0e98ebea4be02d83f6b1fa5b939244597375；`ar0234-preview.sh` 未改，SHA256仍为d3bac689d576bd3428929d11759f453e21d578202ef30ea38aad799cf69d5aa3。
最终源码SHA256为a333a11c8287e43dc075a07859d4a5100dd62d9b58a64a53502baa918e98a278；binary SHA256为9fa27208a4ad8e2f2b4d1f2dadce487f0528dbf360fb03691bda8b94b44dcac5。板端无gcc，实际使用WSL AArch64 GCC和板端原版MPP头文件/库重编译，-Wall -Wextra -Werror通过。
中断前binary曾因采集超时退出并自动回退到旧服务；本轮保存interrupted-failure.log，停止旧采集、等待AIQ准备后启动，最终观察无新增size err/reset；不声称已修复摄像头重复启流根因。

### 四路接入边界与遗留问题

`camera_config.h` 的设计目标是：统一 `camera_worker()` 实现并接入以后，新增摄像头的应用侧只改camera_config.h对应槽位，通用采集/编码/封包逻辑不重写；DTS/驱动、物理链路和ISP容量仍须先验证。
当前 `mpp_stream_multi.c::camera_worker()` 仍返回-ENOSYS，`mpp_zero_copy` 使用-d/-p参数而不读取camera_config.h；因此当前版本还不能承诺“只改camera_config.h即可四路运行”。本轮按范围只改封包，不将未实现能力写为已完成。
启动单次ERR2=0x30000尚未解决，Macbeth色卡CCM校准尚未完成；四路ISP/DDR/CMA/MPP并发和温升没有实测，69.41%仅为CPU预算。

建议commit：`feat(stream): add capture-timestamped MPEG-TS mux for MPP output`

---

## 当前增量：独立MPP单路已验证（2026-12-07）

`mpp_zero_copy.c` 已实现并编译为 `/opt/ar0234/mpp_zero_copy`；当前运行 `/etc/systemd/system/ar0234-mpp.service`，监听169.254.27.40:5100，输出裸H.264 Annex-B。
`ar0234-mpp.service` 当前active但disabled（未设置开机自启动）；原 `ar0234-preview.sh` 保留原内容作为5000端口恢复方案，当前不采集。
下面原架构章节保留作为设计时的历史记录；“独立C程序未实现/当前运行GStreamer”等旧状态以本增量为准，`mpp_stream_multi.c` 仍是未实现的四路骨架。

| 验证项 | 本次实测/证据 |
| --- | --- |
| 120帧编码 | probe120.log：120帧、result=0、CPU14.79%、采集错误0、sequence缺口0 |
| 600帧编码 | trace600.log：600帧、result=0、稳定约60.1fps；trace带来的CPU开销单独统计，不当作正式CPU |
| 解码 | ffprobe对120帧和600帧文件分别完整解码120/600帧；1920x1080、60/1、Constrained Baseline、has_b_frames=0 |
| 持续网络推流 | live.log中frames2400～6500共42个100帧窗口：平均60.1077fps、CPU15.695%，sequence缺口0 |
| GStreamer历史基线 | 60fps、CPU121.5%（单核100%）、ffplay vq平均133KB；非本轮同场复测 |
| ffplay队列 | 使用genpts+setpts后连续300条vq样本均为0KB；协议/时间戳处理不同，不能换算端到端延迟 |
| 慢客户端 | 7秒连接后不读取，网络队列重置计数增加1；采集编码保持约60.1fps、sequence缺口0，等待重新连接 |

`capture_init()` 使用 `REQBUFS(MMAP,count=4)→QUERYBUF→EXPBUF→mpp_buffer_import_with_tag(MPP_BUFFER_TYPE_EXT_DMA)`；原始帧保持单平面NV12，驱动G_FMT为stride1920、vstride1080、sizeimage3110400。
`probe120.log` 输出4个export_fd与mpp_fd一致（11～14），QUERYBUF实际缓冲分配长度3133440；长度按驱动返回导入，图像布局按G_FMT使用1080行，不把额外分配空间误判为1088行图像。
`trace600.strace` 从进程启动记录 `strace -f -yy -e trace=ioctl,read,readv,write,writev,mmap`：4次EXPBUF成功，未出现video11的read/readv/write/writev，导出FD11～14没有mmap调用。
`mpp_zero_copy.c` 没有raw mmap/read/memcpy路径，未链接GStreamer/RGA/兼容库；唯一memcpy复制压缩后的H.264，供网络线程异步发送。该联合证据确认应用原始NV12帧不经CPU复制，不表示压缩包或TCP内核路径没有复制。
`encode_one()` 使用encode_put_frame/encode_get_packet单输入在途、baseline无B帧、split关闭，收到完整输出包后packet_deinit，主循环再QBUF；与官方mpi_enc_test的camera缓冲归还顺序一致。
`net_worker()` 单客户端、非阻塞发送、200ms上限、8包/2MiB队列；客户端接入等SPS/PPS+IDR，慢客户端断开，队列满时清理并要求下一IDR，网络不持有原始缓冲。

`mpp_zero_copy.c` 第一次构建即通过 `-Wall -Wextra -Werror`，未发生源码编译修复重试；板端无gcc、SDK虚拟机不可达，改在Windows WSL Ubuntu安装AArch64交叉工具链，使用板端原版头文件和库链接，未升级板端软件包。
本地构建命令见MPP_ZERO_COPY_REPORT.md，编译日志mpp-build-attempt1.log为空（无警告/错误）；服务注册前systemd-analyze verify通过，仅输出厂家已有其他unit的警告。

当前操作命令：

```sh
systemctl status ar0234-mpp.service --no-pager
journalctl -u ar0234-mpp.service -n 15 --no-pager
# 手动恢复旧方案（正常stop不会触发OnFailure）：
systemctl stop ar0234-mpp.service
/bin/bash /opt/ar0234/ar0234-mpp-fallback.sh
```

`ar0234-mpp.service` 的OnFailure指向ar0234-mpp-fallback.service，后者调用新增fallback脚本恢复旧5000端口；本次未故意破坏正式服务触发OnFailure，脚本已通过bash语法检查。

Windows当前保持绑定源地址的SSH转发：

```powershell
ssh -o ConnectTimeout=10 -o ExitOnForwardFailure=yes -o ServerAliveInterval=15 -N -T -b 169.254.27.39 -L 127.0.0.1:15100:169.254.27.40:5100 root@169.254.27.40
& 'D:\miniconda3\envs\paddleocr_gpu\Library\bin\ffplay.exe' -f h264 -fflags +genpts+nobuffer -flags low_delay -framedrop -threads 1 -probesize 32768 -analyzeduration 100000 -vf 'setpts=N/(60*TB)' tcp://127.0.0.1:15100
```

`setpts`按60fps生成播放时间轴；裸H264不传输采集PTS，直接使用旧命令可能出现nan时钟/积队列。该配置适合本次单路预览，长时间漂移及玻璃到玻璃延迟仍需时钟拍摄验证；若后续需要传输真实采集PTS，应新增有时间戳的封装协议，不能把setpts当成硬件时间戳。
`-d/-p/-H` 已参数化，单设备逻辑可用于不同节点/端口的独立进程；`mpp_stream_multi.c` 还需将该worker集成到既有线程接口，不能声称本次单进程已实现四路。多路仍须修改配置/服务实例、DTS/驱动并验证ISP/CMA/编码吞吐，核心采集编码流程可复用。
启动ERR2=0x30000仍在；本次持续测试无新增size err/reset，色卡校准未完成。端到端显示延迟未测，CPU下降不直接等于延迟下降。

建议commit：`feat(camera): stream AR0234 via direct V4L2 DMA-buf and MPP`

---

记录日期：2026-12-07；硬件目前只有一颗AR0234；内核6.1.118 #6。
本轮交付仅 `camera_config.h`、`mpp_stream_multi.c`、`CAMERA_ONBOARD.md`、`ARCH.md`；不编译、不运行骨架、不覆盖现有推流脚本、不改DTS/驱动/AIQ。

## 先读当前运行状态

`/opt/ar0234/ar0234-preview.sh` 正在提供单路1080p60：v4l2-ctl mmap→stdout→fdsrc→rawvideoparse→mpph264enc→MPEG-TS/TCP。
`ar0234-preview.service` 为临时systemd单元；`ar0234-color.service`、`ar0234-readback.service` 当前active；新文件没有挂入任何服务。
现有端口：板端169.254.27.40:5000，Windows SSH转发127.0.0.1:15000；当前ffplay播放该转发，不能当作新程序5100端口。
`ar0234-preview.sh` SHA256应保持 `d3bac689d576bd3428929d11759f453e21d578202ef30ea38aad799cf69d5aa3`。
板端SSH用户root；凭据不写入交接文件。Windows需要绑定网线源地址169.254.27.39，避免Tailscale同网段路由冲突。

## 1. media-ctl与设备树实测边界

`media-ctl -d /dev/media0 -p | grep -i isp` 本次无输出，media0是rkcif-mipi-lvds。
`media-ctl -d /dev/media1 -p | grep -i isp` 显示rkisp-vir0/rkisp0。

| media/资源 | 节点 | 本次检查结果 |
| --- | --- | --- |
| media0 / rkcif-mipi-lvds | video0～3 | CIF原始流输出，不是4个已验证ISP彩色输入 |
| media0 / rkcif-mipi-lvds | video4～7、8～10 | CIF scale/tools节点，不作为额外ISP实例 |
| media1 / rkisp-vir0 mainpath | /dev/video11 | 已验证NV12单平面、1920×1080、stride1920、sizeimage3110400，当前采集节点 |
| media1 / rkisp-vir0 selfpath | /dev/video12 | 同一ISP的另一输出，链路enabled，未独立验证；不是第二颗摄像头 |
| media1 / rkisp-vir0 ldcpath | /dev/video13 | 链路disabled，未验证 |
| media1 / rkisp-vir0 iqtool | /dev/video14 | 调试输出，不能计为第二路ISP输入 |
| media1 / rkisp-vir0 rawrd | /dev/video15、16 | 回读输入节点，不是NV12摄像头输出 |
| media1 / rkisp-vir0 statistics/params/pdaf | /dev/video17、18、19 | 元数据/控制节点，不是独立摄像头 |
| rkvpss-offline | /dev/video20 | VPSS离线入口，不是新增ISP传感器实例 |
| media2 / rkvpss-vir0 | /dev/video21～24 | VPSS缩放输出，拓扑未接链路，不是4个ISP |
| media3 / rkvpss-vir1 | /dev/video25～28 | VPSS缩放输出，拓扑未接链路，不是4个ISP |

设备树 `/sys/firmware/devicetree/base/isp@27c00000/status` 为okay；`rkisp-vir0` 为okay，`rkisp-vir1～5` 均disabled；所有 `rkisp-virN-sditf` 均disabled。
`/sys/bus/platform/drivers/rkisp` 本次只绑定rkisp-vir0，rkisp_hw只绑定27c00000.isp。
上述命令证明“当前启用1个ISP虚拟实例、1路传感器”，不能证明“最多6颗摄像头同时1080p60”；设备树预留节点数量不是并发吞吐保证。
下一位GPT需查RK3576技术资料/当前BSP的ISP时分调度、CSI/CIF路由、MPP并发能力和板级接线；本轮没有确认最大并发数，也未启用任何disabled节点。

## 2. 已验证与未验证必须分开

| 路径 | 证据 | 状态 |
| --- | --- | --- |
| 原GStreamer单路 | ffprobe最终175帧约60.00fps；采集日志60.11fps；top合计约121.5% CPU | 当前运行方案 |
| 原生v4l2src DMA-buf→MPP | source/encoder input均DMA-buf，但NM12双内存平面；MPP记录RGA转换；600采集/467编码，46.65fps | 不采用 |
| v4l2src mmap回退 | 120采集/103编码，约50.32fps | 不采用 |
| 单平面兼容库实验 | 600采集/600编码，60.11fps；600次using imported buffer，0次RGA | 曾验证，但用户要求停止；现已撤回加载，禁止自动重启此方案 |
| 独立V4L2 + MPP C程序 | 尚未编写/编译/运行最小120帧验证 | 目标方案，不能标为已通过 |
| 四颗AR0234同时1080p60 | 只有一路硬件已接 | 未验证 |

`DMABUF_RESULT.md` 和 `diagnostics-dmabuf-20261207/*.log` 保存上述实验；目录中的preview.diff是已撤回实验，不是待部署补丁。
`ar0234-v4l2-contiguous.c/.so` 仅实验存档；当前进程maps没有加载它，不能为新架构重新启用LD_PRELOAD。
“当前BSP原生GStreamer路径未实现真正零拷贝”不等于“MPP硬件不支持DMA-buf”；独立程序必须从真实单平面NV12、EXPBUF和MPP导入重新验收。
121.5% CPU以单核100%计，四倍约486%，不能仅凭这个数字断言8核RK3576一定不能四路；仍须测CPU调度、DDR、ISP/编码器吞吐与温升。

## 3. camera_config.h与线程接口

`camera_config[]` 固定4个槽位、cam0 enabled，其余enable=0且设备/传感器/ISP标识NULL；每路描述设备、媒体身份、ISP归属、分辨率、帧率、格式、缓冲数量、码率和TCP绑定端口。
`CAMERA_VIDEO_DEFAULTS` 默认1080p60/NV12/8Mbps/GOP15/capture_buffers6/max_pending2；6是请求值，`camera_v4l2_init()` 必须接受并验证实际返回数，不能硬编码只循环4个索引。
新程序预留cam0～3端口5100～5103，旧脚本5000保持不变；这些新端口本轮没有监听。
`main()` 仅为enabled槽位创建pthread，线程入口固定为 `void *camera_worker(void *opaque)`；disabled槽位不创建线程、不打开设备、不分配MPP。
`camera_worker_args_t` 持有只读配置指针、独立停止标志和结果码；每路runtime独占V4L2 fd、导出FD集合、MPP context/group、TCP fd、统计和清理状态。
`camera_worker()` 当前只返回-ENOSYS；main会报告失败，不能把骨架当成能采集的程序。本轮没有编译它。

规划链路：

```text
camera_config[]
  └─ main(): skip disabled, validate enabled, create/join workers
       ├─ cam0 worker → V4L2 fd0 → DMA-buf set0 → MPP ctx0 → TCP :5100
       ├─ cam1 worker → V4L2 fd1 → DMA-buf set1 → MPP ctx1 → TCP :5101
       ├─ cam2 worker → V4L2 fd2 → DMA-buf set2 → MPP ctx2 → TCP :5102
       └─ cam3 worker → V4L2 fd3 → DMA-buf set3 → MPP ctx3 → TCP :5103
```

图中的四路是软件槽位，不声明四个独立物理ISP；`isp_resource`用于将来协调共享ISP/AIQ，线程独立不代表硬件资源独立。

## 4. camera_worker()实现契约

`camera_config_validate()` 跳过disabled行后检查节点/媒体身份、非零fps/尺寸、唯一设备、唯一host:port、ISP共享约束和资源预算；不完整enabled配置必须失败，不许回退到video11。
`camera_aiq_attach()` 先查现有AIQ owner，按ISP资源管理引用；不能每个工作线程无条件启动新AIQ进程。现有ar0234_aiq.py订阅启停事件，多次启流后曾出现WAITING/黑屏，需单独验收。
`camera_v4l2_init()` 用S_FMT/G_FMT确认V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE + V4L2_PIX_FMT_NV12且num_planes=1，读取真实bytesperline/sizeimage/plane offsets，不能写死3110400作为所有设备的分配长度。
`camera_v4l2_init()` 导出流程为REQBUFS(memory=MMAP)→QUERYBUF→EXPBUF；REQBUFS(memory=DMABUF)是导入外部DMA-buf，不能用作驱动缓冲区导出。
`camera_mpp_init()` 为每路建立独立编码上下文，按实际MPP头文件使用mpp_buffer_import；1080与1088对齐、水平/垂直stride、FD长度必须匹配，不能悄悄插入RGA/memcpy回退。
`camera_mpp_submit()` 保留输入缓冲区索引与MPP frame关联；`camera_capture_requeue_completed()` 仅在MPP不再访问输入后QBUF，不能简单地在put_frame返回后立即归还。
`camera_mpp_drain()` 处理异步背压、超时、分片包与EOS；实际输入释放语义须核对已安装MPP示例/API，不能假定每个输入立即对应唯一包。
`camera_tcp_send_nonblocking()` v1仅发送H.264 Annex-B字节流，SPS/PPS随IDR重复；v1不含MPEG-TS、音频或自定义帧头，ffplay按 `-f h264` 解码。
`camera_tcp_send_nonblocking()` 对partial write保留字节偏移，使用有界压缩包队列和有限poll；队列满/慢接收时断开该客户端，后续从SPS/PPS+IDR重接，不能丢任意半包再继续发送。
`camera_tcp_send_nonblocking()` 不得为网络阻塞持有raw DMA-buf；每路初期只支持一个客户端，无客户端仍完成采集/编码释放，防止网络故障耗尽V4L2队列。
`camera_collect_metrics()` 用CLOCK_MONOTONIC记录DQBUF、提交、输出包、发送完成和队列峰值；明确区分每路真实帧率、掉帧数、进程/线程CPU，TCP发送完成也不是屏幕显示时间。
`camera_runtime_destroy()` 按已初始化标记清理本通道；停止输入后排空/取消MPP、解除FD引用、STREAMOFF、关闭导出FD、释放V4L2缓冲区/MPP上下文/socket和自有AIQ引用，禁止在仍被MPP读取时释放DMA-buf。
`main()` 的未来监督逻辑只报告/回收故障通道；不自动reboot、不解绑DPHY、不重置其他通道，共享ISP故障仍需上报为共享资源故障。

## 5. 四路资源验收门槛

`camera_config.h` 的4×1920×1080×60约497.7Mpixel/s；每路8Mbps编码目标合计32Mbps，网络带宽不是ISP/MPP并发能力的证明。
NV12每路每帧3110400字节，单次写入每秒约186.6MB，四路约746.5MB/s；DMA-buf消除CPU复制也不消除采集/编码DDR读写。
此前 `/proc/meminfo` 的CmaTotal为49152kB；4路×6缓冲×3133440字节约75.2MB，已超过48MiB CMA量级，另有ISP/MPP内部缓冲。必须核对真实allocator/IOMMU/可回收CMA使用，不能据此直接断言必失败或擅自改DTS内存。
`camera_mpp_init()` 实现后按1→2→4路测真实编码完成率、CMA/内存、温度/降频、错误计数和CPU；仅启用新的config行不能绕过ISP虚拟实例/传感器DTS/硬件链路接入。

## 6. 下一位GPT开始位置

1. 阅读ARCH.md、CAMERA_ONBOARD.md、DMABUF_RESULT.md，先用systemctl/ps确认当前单路预览，避免与video11争用。
2. 只读查找 `find /usr -name 'librockchip_mpp*' -o -name 'rk_mpi.h' -o -name 'mpp_buffer.h'` 和 `find /usr /opt -name 'mpi_enc_test*'`，核对已安装MPP ABI、示例、编译器/交叉工具链；本轮未执行MPP环境验证。
3. 按上一请求先新增独立 `/tmp/mpp_dmabuf_test.c`，实现单平面EXPBUF→mpp_buffer_import，120帧写/tmp/test.h264、打印真实CPU/帧耗时，验证解码与图像stride；当前不存在这个已通过的C程序。
4. 单路直接MPP验证通过后再实现 `camera_worker()` 及声明的生命周期接口；不重写main/config布局，不加载停用兼容库。
5. 实现后先使用独立端口5100验证；安排video11采集所有权切换时遵守最新用户授权，覆盖现有ar0234-preview.sh前必须暂停询问。
6. 第二颗硬件接入时按CAMERA_ONBOARD.md填camera_config[1]，先独测再双路；未确认实际节点前cam1～3继续disabled。

## 7. 未解决问题与本轮验证

`dmesg` 每次启流单次ERR2=0x30000尚未解决，历史重复启流曾出现size err/reset；本轮仅只读检查，没有重启采集验证该问题。
`color-settings.json` 白平衡仍为经验值[1.2,1,1,1.5]，当前没有实物Macbeth24色卡，未完成CCM校准；不以普通场景照片拟合色卡矩阵。
`ffplay` vq/PTS/M-V不是端到端显示延迟；直接MPP与四路方案的CPU/延迟均未测量，不能填入推算值当验收结果。
本轮仅核对四个新增文件、板端/本地内容哈希和文档引用；按用户要求未编译骨架，未修改任何现有服务、运行脚本或Git仓库。

建议commit message：`docs(camera): scaffold four-channel configuration and MPP handoff`
