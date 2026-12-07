# 二进制索引与来源

SDK基线提交：`6ed4b0d2901d33726f27fa43567b4cbd9f86d386`；本次恢复驱动SHA256：`a2fbec0b4b50abebb9cd93ac10b16f2b1f14d828707be85cdf2479dff552f7b0`。

| 本机产物 | SHA256 | 状态 |
|---|---|---|
| `boot-before.img`，64MiB原分区备份 | `80f9b0a0d7cc7262091407b48fa8cd924b1cf205c9d9a0447ebca36193c1ab7c` | 恢复依据 |
| `boot-timing.img` | `9e0556e41ffdf65328a62879be8e746d58044a45a559b2ac16786390cc9281a4` | 最后恢复且三次重启验证的#6 |
| `boot-delay.img` | `f7e8c954876d689daa15de07482c4c6ac357460647cc986c7d7962dbf59c94ea` | #7无效诊断，已回退 |
| `boot-csi-order.img` | `e5f69e0c497a05725553d36d1fe8a1c3bc482923f6d2b77cafcb90411c339ab7` | #8无效诊断，已回退 |
| `boot-lp-test.img` | `073ae2f812eafad4de8eac6cb706965db24c630f40fa4862ea0b0228ffb69154` | #9无效诊断，已回退 |
| `AR0234_20261206_color_60s.mp4` | `955164da7b0b090b4c86efa024baf0b8411daab94f83bd1422ce62194518e293` | 普通场景样片，未色卡校准 |

镜像、原始RAW/NV12和一分钟录像体积较大，保留于用户本地，未纳入Git历史。仓库有两张效果图、源码、IQ、补丁与可验证日志；不含完整厂家SDK、rootfs、编译工具链、RKDevTool或librkaiq二进制。

`reference/ar0234-before-cif-fixes.c` 是本次CIF适配前已有的AR0234驱动。`patches/applied/history/0003` 对此文件应用CIF零字段和QUICK_STREAM修复，`0004` 继续加入启动与时序适配；合成结果应逐字节等于 `driver/ar0234.c`。完整SDK集成使用 `patches/applied/0001`，不能重复应用历史patch。
