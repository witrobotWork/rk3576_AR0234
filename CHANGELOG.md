# 修改记录

## 2026-12-07 — MPP DMA-buf单路预览

- 新增单路V4L2 DMA-buf直导MPP的H.264编码路径，不在CPU侧访问NV12原始帧。
- 新增基于采集时间戳的MPEG-TS PTS/PCR封装和有界TCP发送队列。
- 新增systemd服务、GStreamer回退脚本、MPEG-TS协议校验工具和机器可读结果摘要。
- 实测60.108fps、CPU平均17.35%、ffplay队列平均0.553KB；保留峰值超限和四路线性估算边界。
- 启动ERR2和色卡校准仍未解决；未修改V4L2缓冲、MPP导入、驱动或设备树逻辑。

## 2026-12-07 — GitHub工程归档

- 按组织参考仓库拆分driver/device-tree/config/runtime/iq/docs/validation。
- 从实际SDK取回最终恢复源码、集成补丁及基线提交，核对驱动SHA256。
- 收录2026-12-06三次重启、稳态与ERR2诊断证据，脱敏非CSI网络标识。
- 收录被撤回实验diff，明确不能作为修复应用；保留经验WB，不生成虚构CCM。
- 未重新刷写开发板或新增硬件验收结论。

## 2026-12-06 — 启动、时序与画质基线

- CIF零字段模式枚举/QUICK_STREAM适配。
- 初始化前移至s_power，厂家寄存器表保留；补齐HBLANK/VBLANK与实际帧率。
- ISP回读模式、AIQ开停事件生命周期、手动WB 1.2/1/1/1.5。
- 进行延时、CSI reset顺序、LP参数对照后全部撤回无效诊断代码。
- 恢复#6，三次重启各600帧连续；每次仍有单次ERR2=0x30000。
