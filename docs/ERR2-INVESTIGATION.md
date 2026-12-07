# RK3576 / AR0234 ERR2 排查报告

更新日期：2026-12-06 14:25（按 Windows 客户端日期；开发板系统日期不正确）。

## 当前结论

**ERR2=0x30000 尚未修复，根因尚未确认。** 现有证据把触发窗口定位到 AR0234 正式启流后的约 1.6ms；修改等待时间、CSI reset 顺序、MODE_SELECT 接口和有限的 LP 接收参数都没有消除它。不能用连续采集正常来替代“ERR2 已消失”的验收条件。

开发板已恢复经过验证的 `boot-timing.img`，内核 `6.1.118 #6`；本轮无效诊断修改已从 SDK 源码撤回。最终镜像没有作为交付物烧录。

用户确认没有实物 Macbeth/ColorChecker 24 色卡，因此 `/opt/ar0234/color-settings.json` 保留经验白平衡 `[1.2, 1.0, 1.0, 1.5]`。本轮没有拟合或下发新的 CCM，也没有生成虚假的校准前后对比、DeltaE。

## 可重复证据

1. `../validation/2026-12-06/verified.trace` 中，I2C4 地址 0x10 写 `30-1a-20-5c` 时间为 1007.006881，IRQ92 时间为 1007.008508，间隔约 1.627ms。
2. `../validation/2026-12-06/cleanboot-summary.json`：#8 干净启动后的 600、600、3600 帧全部连续，序号跳变为 0；每次采集仅出现一次 ERR2，无新增 IOMMU fault 或尺寸错误。
3. `../validation/2026-12-06/lp/summary.json`：profile=0、2、3 各完成 120 帧，仍有 ERR2；profile=1 只收到 8 帧，随后有 85 条尺寸错误，退出码 124，已停止此组并恢复默认。该失败组未在独立重启后复现，因此不能把尺寸错误完全归因于采样极性；它也不能作为修复方案保留。
4. `/sys/kernel/debug/gpio` 表明 trace 中 GPIO13 的 consumer 是 `work`（指示灯）；不是摄像头 reset。AR0234 DTS 没有连接可控 reset/xvclk，本模块使用自身 24MHz 时钟。ftrace 不能代替 MCLK/LP 电气波形测量。

## 排查项目与结果

| 假设/检查位置 | 已做测试 | 结论 |
|---|---|---|
| `ar0234_initialize()` 初始化期间产生短流 | 初始化前移至 `ar0234_s_power()`，正式启流前待机 | 启动序号连续性改善，ERR2 仍存在 |
| `ar0234_s_stream()` 需要更长稳定时间 | `stream_on_delay_us` 0/1000/10000/100000 | 每组 120 帧，仍单次 ERR2；撤回诊断参数 |
| `csi2_start()` 比 DPHY 过早释放 reset | 保持 CSI reset，DPHY 完成后再释放 | N/Y 各 120 帧，均单次 ERR2；撤回诊断参数 |
| AR0234 启流寄存器选择不合适 | `0x301A` 和 8位 `0x301C` 对照 | 均单次 ERR2；恢复原默认接口 |
| LP 接收极性/迟滞不匹配 | 厂家 `RKMODULE_GET_CSI_DPHY_PARAM` 接口，profile 0～3 | 0/2/3 无效，1 导致尺寸错误；整项撤回 |
| `0x31BC`、消隐或残留复位状态 | 原/替代 TIMING4、加大 VBLANK、软件复位 | 未消除 ERR2；恢复厂家寄存器值 |
| MIPI 电气边沿或发端 LP→HS 序列问题 | 软件 trace、稳态长采集、源码核查 | 尚不能证实或排除，需对应寄存器说明或物理测量 |

## 代码与系统处理清单

| 文件/位置 | 本轮处理 | 原因与可能影响 |
|---|---|---|
| `/home/topeet/rk3576/sdk-work/kernel-6.1/drivers/media/i2c/ar0234.c` | 增加后撤回 `stream_on_delay_us`、`dphy_lp_profile`；恢复已有时序/控制适配 | 诊断没有解决 ERR2；保留既有 QUICK_STREAM、帧时序和初始化改进 |
| `/home/topeet/rk3576/sdk-work/kernel-6.1/drivers/media/platform/rockchip/cif/mipi-csi2.c` | 增加后撤回 `ar0234_receiver_after_dphy` | 复位顺序对照无效；恢复本轮前文件内容 |
| `/dev/disk/by-partlabel/boot` → `/dev/mmcblk0p3` | 临时测试 #7/#8/#9，最后恢复 #6 `boot-timing.img` 并回读校验 | 清除无效诊断内核；不是最终交付镜像 |
| `/opt/ar0234/ar0234_aiq.py`、`color-settings.json` | 本轮保持原文件和白平衡 | 没有实物色卡，不能做专业 CCM 校准 |
| `/etc/systemd/system/ar0234-color.service` | 诊断时临时停止，恢复后由开机启动并验证 | 防止参数节点争用；最终应为 active/enabled |
| `patches/experiments-reverted/` 下的 `dphy-lp-diagnostic.patch`、`receiver-delay.patch`、`csi-reset-order.patch` | 保留全部诊断 diff | 供复现；不是建议合入的修复 |
| `patches/experiments-reverted/revert-diagnostics.patch` | 保留准确撤回 diff 和行号 | 说明最后恢复了哪些代码 |

SDK 分支：`codex/ar0234-rk3576`。修改前检查过 `git status --short` 和 `git branch --show-current`，保留原有其他修改。该段记录2026-12-06的诊断状态；2026-12-07已单独建立本归档仓库并按用户要求提交上传。

恢复后源码 SHA256：

- `driver/ar0234.c`：`a2fbec0b4b50abebb9cd93ac10b16f2b1f14d828707be85cdf2479dff552f7b0`
- `mipi-csi2.c`：`03808c14db491661364875d7125e4896cd98178825ca526058f848b9072c4974`
- `boot-timing.img`：`9e0556e41ffdf65328a62879be8e746d58044a45a559b2ac16786390cc9281a4`

## 重启回归

使用同一命令，每次在独立 boot_id 下保存开始/结束 dmesg 与 AIQ journal：

```sh
timeout -s INT -k 2 20 v4l2-ctl -d /dev/video11 \
  --set-fmt-video=width=1920,height=1080,pixelformat=NV12 \
  --stream-mmap=4 --stream-count=600 --stream-to=/dev/null --verbose
```

| 回归次数 | 独立 boot_id | 帧数 / 序号 | ERR2 次数 | 新增尺寸错误、IOMMU fault、恢复 |
|---|---|---|---|---|
| 1 | d005e6ad-4b42-4c39-8053-0458df6973b4 | 600 / 0～599，零跳变 | 1 | 0 |
| 2 | aae5ef5b-32e3-4df3-92be-fc4a04c5f494 | 600 / 0～599，零跳变 | 1 | 0 |
| 3 | eec54532-125d-476a-ac93-fc725ba9b4f0 | 600 / 0～599，零跳变 | 1 | 0 |

三次 `ar0234-color.service`、`ar0234-readback.service` 均 active，AIQ 回读均为 `[1.2000000476837158, 1.0, 1.0, 1.5]`。最后检查 `rdbk_auto=Y`、`init_before_stream=Y`、`mode_select_stream=N`；三个新诊断 sysfs 参数均已不存在，`ar0234-color.service` 的 NRestarts=0。eth1 为 UP、169.254.27.40/16，三次均可从 Windows 通过 SSH 登录。

原始日志与机器可读汇总保存在 `../validation/2026-12-06/reboot-validation/summary.json`。这证明恢复后的采集与自启动通过三次回归，**ERR2 消失这一验收项三次均未通过**。恢复后的源码增量 `make ... Image -j6` 返回 0，`git diff --check` 通过；重新构建输出未替换当前已验证的 #6 镜像。

## 遗留风险与下一步证据

- 需要 RK3576 当前 CSI host 版本的 `ERR2[19:16]` 正式定义，以及 AR0234 模组供应商对 `0x31B0～0x31C6` 和 LP→HS 上电序列的说明。现有 `mipi-csi2.h` 没有定义 bit16/17；其他 SoC 的 ERR_CONTROL 表不能直接当作 RK3576 的结论。
- 如果供应商资料仍无法解释，需要在首次启流时同步测量模块电源、24MHz 时钟、clock/data lane 的 LP→HS 过程；示波器/探头带宽需满足对应接口测量要求。没有硬件测量，软件延时试验不能排除电气问题。
- ISP 仍使用 `rdbk_auto=Y` 回读模式；在线模式的 FS/FE 问题尚未解决，回读增加 DDR 负载与延迟。
- 先前直接通过 `/dev/mem` 跨 stream-off 读 CSI 寄存器导致硬锁；后续不再执行该脚本。热解绑 DPHY 也不再用于恢复，因为厂家 notifier 清理不完整。
- 失败寄存器/LP 对照可能留下 ISP/DMA 状态，已通过恢复镜像和重启回归处理；没有将这类故障算作稳定性通过。
- 没有实物色卡时，仅保留当前经验白平衡；换光源后颜色可能变化。

建议 commit message（仅用于此前已验证的基础适配，本轮无效诊断不合入）：

`fix(media): prepare AR0234 before CSI start and report exposure timing`
