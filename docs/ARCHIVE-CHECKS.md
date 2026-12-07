# 2026-12-07 归档检查

本页记录上传前静态检查；本次没有重新采集或烧录开发板。

| 检查 | 结果 |
|---|---|
| 虚拟机SDK分支/状态 | `codex/ar0234-rk3576`，检查后只读取源码；保留既有其他改动 |
| 最终驱动 | VM、归档文件与2026-12-06恢复记录SHA256一致 |
| SDK集成补丁 | 在基线提交的六个原文件副本上，`git apply --check`及应用0001/0002均成功；生成的驱动与当前SDK逐字节一致 |
| 历史驱动补丁链 | 以`reference/ar0234-before-cif-fixes.c`为起点，按history/0003、0004应用后检查最终驱动 |
| Python/JSON与清单 | `python3 tools/verify_archive.py`、逐文件SHA256校验 |
| 三次600帧 | 从capture重新解析序号，全部0～599；before/after增量各有1次ERR2，无新增尺寸/IOMMU错误 |
| 文档链接 | README和docs/中的仓库内Markdown文件路径检查 |
| 凭证扫描 | 未发现API token、私钥或硬编码密码；日志无关网络标识脱敏 |
| Git | `git diff --check`及暂存后`git diff --cached --check`；原始日志和diff上下文保留原空白，按.gitattributes排除其空白格式检查 |

运行配置依赖板端AIQ ABI；Linux C源码只在2026-12-06的完整SDK中构建过，归档脚本不把静态检查当作新硬件验收。
