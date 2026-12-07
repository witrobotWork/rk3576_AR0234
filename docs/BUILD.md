# SDK 构建

## 来源与适用范围

厂家 SDK：`rk3576_linux6.1_sdk20261127`；基线提交 `6ed4b0d2901d33726f27fa43567b4cbd9f86d386`，原分支 `codex/ar0234-rk3576`。实际驱动编译至 Linux 6.1.118，使用 SDK 自带 aarch64 GCC 10.3 工具链。需要完整 SDK、厂家合法提供的 Ubuntu rootfs 和工具；仓库不包含这些二进制。

## 应用补丁

在 SDK 内先运行 `git status --short`、`git branch --show-current`，为本任务创建工作分支。下面命令中的 `ARCHIVE` 指向本仓库绝对路径；补丁从 SDK 根目录应用。

```sh
ARCHIVE=/path/to/rk3576_AR0234
git apply --check "$ARCHIVE/patches/applied/0001-rk3576-ar0234-integration.patch"
git apply "$ARCHIVE/patches/applied/0001-rk3576-ar0234-integration.patch"
git apply --check "$ARCHIVE/patches/applied/0002-sdk-multi-dtb-ar0234.patch"
git apply "$ARCHIVE/patches/applied/0002-sdk-multi-dtb-ar0234.patch"
git diff --check
```

`0001` 含最终驱动、DTS/DTSI、Kconfig/Makefile、内核配置和新增 SDK 变体。`0002` 注册 AR0234 multi-DTB 名称，并在厂家 `create_multi_dts()` 未匹配 LCD include 时构建指定板型，避免自定义板型没有产物。不要重复把 `patches/applied/history/` 再应用到最终驱动；它们仅解释演进过程。

补丁以当前 SDK 基线生成；若 `git apply --check` 失败，先比较 SDK 差异，不要强制覆盖已有驱动。`patches/experiments-reverted/` 不是构建依赖。

## 厂家构建入口

首次完整 SDK 使用厂家的入口：

```sh
./build.sh init
# 在菜单选择 rockchip_rk3576_core_ar0234_ubuntu_defconfig
./build.sh kernel
./build.sh updateimg
```

本轮没有重新运行最后两条作为归档验证；它们是厂家入口。不要把 `build.sh updateimg` 生成成功解释成摄像头验收通过，生成镜像也不等于获得烧录授权。

## 已配置 SDK 的快速增量构建

```sh
export SDK_ROOT=/path/to/rk3576/sdk-work
export JOBS=6
sh /path/to/rk3576_AR0234/scripts/build-kernel.sh
```

脚本要求 `kernel-6.1/.config` 已存在；不主动覆盖当前 defconfig。产物为 `kernel-6.1/arch/arm64/boot/Image`。本轮恢复源码后执行同等 `make ... Image -j6` 返回 0；最后板上仍运行已验证的 #6 镜像，没有用归档时的新构建替换。

## FIT 辅助工具

`tools/repack_boot.py` 是本次诊断使用的辅助工具，仅针对匹配板卡的无有效配置签名 FIT 备份。它验证原 payload 哈希，仅替换 kernel，保留 fdt/resource，并重新校验。依赖 `fdtget`、`fdtput`、`dtc` 与匹配的 `mkimage`。

```sh
python3 tools/repack_boot.py /path/to/boot-backup.img \
  "$SDK_ROOT/kernel-6.1/arch/arm64/boot/Image" "$SDK_ROOT/u-boot/tools/mkimage" \
  /path/to/new-test.img /path/to/new-empty-work-dir
```

它不签名、不刷写分区，不代替厂家最终镜像流程。签名镜像、分区布局或 DTB 不匹配时不能套用本次流程。
