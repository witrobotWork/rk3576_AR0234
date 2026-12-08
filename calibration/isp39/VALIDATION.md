# 2026-12-08 工具链验证摘要

本文件是会话观察的人工整理，不是逐字原始日志，也不代表日后启动状态。

## 板端

```text
OS: Ubuntu 24.04.5 LTS
kernel: Linux 6.1.118 aarch64
compatible: rockchip,rk3576-evb1-v10 / rockchip,rk3576
librkaiq.so: AIQ v6.0x30.4
existing service: /usr/bin/rkaiq_tool_server
existing service startup build marker: 20240429_153335
existing service SHA256: 84ecec494e22e49f704c94273250654e6a1c1092d48f18d196e7b66626bf55a3
linked_sensor: 0
main_path: /dev/video11
self_path: /dev/video12
rawrd0_m_path: /dev/video15
rawrd2_s_path: /dev/video16
ToolServer using socket node /tmp/UNIX.domain0
ToolServer connect AIQ success, path=/tmp/UNIX.domain0
LISTEN 0.0.0.0:5543
```

这证明无有效 Sensor 时，本次软件状态下仍可建立 ToolServer/AIQ 通信。没有启动采集，没有证明 AR0234 能出帧。

## 网络与 Tuner

1. Windows 默认未绑定源地址的 TCP 连接到 169.254.27.40:5543 超时。
2. 绑定 Windows 有线网卡 169.254.27.39 后 TCP 连通，板端记录 `New client: [169.254.27.39:64990]`。
3. 建立回环地址 SSH 转发，Tuner 使用 127.0.0.1；用户确认成功读取版本并 Connect。
4. 板端收到协议请求并发回数据，连接 ESTABLISHED。

整理的协议日志片段：

```text
New client: [127.0.0.1:47446]
tcp recv finish. receive/size: 57/57
tcp send to pc finish. send/size: 85/85
tcp recv finish. receive/size: 152/152
get magic success
cmd_id:1
tcp send to pc finish. send/size: 76/76
tcp send to pc finish. send/size: 128/128
ESTAB 127.0.0.1:5543 <-> 127.0.0.1:47446
```

不依据这段片段推断未知命令的全部语义；“按钮成功”的证据来自用户界面确认，“通信建立”的证据来自板端日志。

## 离线文件

- 用户界面提示 `Save json IQ success!`。
- 保存文件为 examples/offline_test_RK3576_v6.0x30.4.json，562441 字节。
- SHA256：64a9d7b9b97414243603a1a4ec5f55e019c0e0f45c36bf9d3b48dbb6b369506a。
- JSON 解析成功，normal/day、normal/night、hdr/day 存在。
- normal/day 有 30 个模块；BLC、BayerTNR 的缺失字段被补齐。
- 用户重新导入，Output 显示 `Load IQ`，并展示 BLC 参数页面。
- 未成功完成 obR_val=1 的 UI 编辑回归；不得记录为编辑测试通过。

## 已知限制

- Tuner v3.5.5 是 Test 包，不是已确认稳定版。
- 下载的 rkaiq_tool_server-V2.3.3-aarch64 与板上成功运行的程序 SHA256 不同，不能复用后者的验证结论。
- 公共源码快照是 v6.0x8.0，与本地 SDK v6.0x30.4 不同。
- 不包含实拍标定、图像质量或 RAW 抓取通过的结论。
