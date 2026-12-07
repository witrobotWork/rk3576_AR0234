# 来源与许可边界

本仓库是混合工程归档，不把全部内容重新授权为单一许可证。私有可见性也不改变上游许可或SDK使用条件。

| 内容 | 来源/声明 |
|---|---|
| `driver/ar0234.c` 与原始驱动基线 | 现有RK3576适配及本次修改；文件SPDX `GPL-2.0`。寄存器表来自DECXIN-3478V1 24MHz双lane RAW10厂家配置 |
| `device-tree/*.dts*` | 在厂家板型上的AR0234新增适配；文件SPDX `(GPL-2.0+ OR MIT)` |
| `patches/applied/0001/0002` | 基于厂家SDK提交 `6ed4b0d2901d33726f27fa43567b4cbd9f86d386`；所修改Linux/SDK文件沿用各自许可；共享脚本及SDK整体授权以厂家原包为准 |
| 撤回的 `mipi-csi2.c` 实验diff | Rockchip Linux CIF驱动上的小范围诊断修改；原文件SPDX `GPL-2.0`，原版权Rockchip |
| IQ JSON与生成脚本 | 从当前SDK ISP39工程配置调整而来；没有核实到独立可自由再分发授权，不赋予新的宽松许可，仅作为本组织有权限的SDK项目基线存档 |
| AIQ运行脚本、构建/归档辅助脚本、报告与效果图 | 本任务工程产物；不替代用户对外分发授权，仓库不新增第三方商用许可承诺 |
| `LICENSES/` | 从同一SDK的Linux许可证目录保留，供已有SPDX声明引用，不表示整个仓库采用这些许可 |

参考而未复制整套代码的项目包括：`Kurokesu/ar0234-rpi-driver`、对应Jetson驱动、`DingWH03/ar0234_driver`、`zuichu35/rk3588-ar0234`、`dennishu0902/d3-ar0234`、`azimuthconcepts/Az-ar0234-rdk-x5`、Rockchip develop6.6/6.12与Armbian CIF驱动。它们只用于寄存器/接口对照；其他SoC和4-lane模式并未作为本板可用配置直接交付。

仓库结构参考同组织现有两仓库。未复制其完整驱动/IQ，也没有把其他平台标定结果当作本AR0234模组校准。

对组织外再分发前，应逐项核实SDK、IQ和厂家寄存器资料的授权。原始账户凭证、API密钥、完整会话记录与无关Codex配置不在本仓库中。
