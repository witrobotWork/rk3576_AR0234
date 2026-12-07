# 修改清单与影响

最终源文件为 `driver/ar0234.c`，SHA256 `a2fbec0b4b50abebb9cd93ac10b16f2b1f14d828707be85cdf2479dff552f7b0`。精确 diff/行号见 `patches/applied/0001-rk3576-ar0234-integration.patch` 与 `patches/applied/history/`。

| 文件 / 函数 | 修改 | 原因 | 可能影响 |
|---|---|---|---|
| `driver/ar0234.c` / `ar0234_enum_frame_interval()` | 接受零输入字段，回填 code/width/height | 厂家 CIF 用零字段查询导致 dummy size=0 | 仍严格拒绝不支持的非零模式 |
| 同文件 / `ar0234_ioctl()`、compat ioctl | 支持 QUICK_STREAM | CIF 快速恢复需要可用的开停接口 | 仅在驱动保持 streaming 状态时接受恢复启动 |
| 同文件 / `ar0234_initialize()`、`ar0234_s_power()` | 完整初始化前移，最后待机20ms | 减少接收端看到初始化短流 | 首次打开增加约1秒；未解决单次ERR2 |
| 同文件 / `ar0234_set_stream()` | 可选8位MODE_SELECT，默认关闭 | 已做0x301A/0x301C对照 | 默认仍为厂家0x301A开停流 |
| 同文件 / controls、frame interval | HBLANK=800，VBLANK=21，报告实际帧率 | AIQ正确换算曝光时序 | 硬件VTS不变，未标定模拟增益曲线 |
| `device-tree/*.dts*` | 新增独立AR0234板型及双lane端点 | 适配本次CAM0接线 | 不适用于其他接口/有外部时钟的模组 |
| `config/*defconfig`、SDK Kconfig/Makefile | 注册驱动与独立板型 | 可选择AR0234构建 | 依赖匹配厂家SDK |
| `0002-sdk-multi-dtb-ar0234.patch` | 空LCD列表回退、注册multi-DTB | 自定义板型需要产生指定镜像 | 改到共享SDK打包脚本，升级后应复核 |
| `runtime/ar0234_aiq.py` | ISP开停事件驱动AIQ生命周期 | 避免重复采集的SOF序号失配 | 依赖当前librkaiq ABI和params事件 |
| `runtime/systemd/*` | 开机回读、单独AR0234 AIQ | 当前在线模式FS/FE不稳定 | 增加DDR负担，避免重复AIQ服务 |
| `config/color-settings.json`、`iq/*` | 经验WB、保守曝光及关闭外来校准 | 改善偏绿、不冒用其他sensor标定 | 不代表专业色卡/LSC校准 |

## 已撤回试验

`patches/experiments-reverted/` 记录了0～100ms启流等待、DPHY后释放CSI reset、LP采样极性/迟滞的完整diff；最终 `driver/ar0234.c` 和厂家 `mipi-csi2.c` 均不含这些诊断选项。`revert-diagnostics.patch` 展示精确回退过程。不可把实验补丁当作推荐修复一起应用。

## 验证与尚未达成项

恢复源码增量编译返回0，`git diff --check`通过；板上#6三次重启各600帧序号连续。ERR2三次均出现，根因未证实；没有完成色卡CCM、在线ISP模式或长时间可靠性验收。见 [RESULTS.md](../validation/2026-12-06/RESULTS.md)。

建议基础适配提交标题：`fix(media): prepare AR0234 before CSI start and report exposure timing`。本次GitHub归档提交只归档代码/证据，不代表ERR2修复。
