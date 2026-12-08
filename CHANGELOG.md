# 修改记录

## 2026-12-08 — ISP39 标定工具和连接验证归档

- 新增 calibration/isp39：Tuner v3.5.5 Test、官方指南、噪声图、下载的 ARM64 ToolServer、固定提交的公共源码快照和离线 IQ 副本。
- 大文件通过 Git LFS 存放；新增来源、大小、SHA-256 及版本说明。
- 记录 IQ 加载/保存/重新加载与经 SSH 转发的 Get AIQ Version / Connect 成功结果。
- 区分已运行的板上原有 ToolServer、未运行的 V2.3.3 下载程序、较旧的公共源码；不新增 AR0234 出图或标定通过结论。
- 既有驱动、设备树和运行配置保持不变。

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
