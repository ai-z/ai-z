# NVIDIA GPU

AI-Z 从已安装的驱动加载 NVIDIA 管理库（NVML）。按 **F2** 查看型号、驱动版本和 PCI 地址。如果不同工具的 GPU 编号不同，可以通过 PCI 地址识别同一张卡。

## 比较利用率和显存 {#compare-utilization-and-memory}

```sh
ai-z dmon -s pucmt -c 5 -d 1
```

| 列 | 查看要点 |
| --- | --- |
| `util`、`sm` | GPU 忙碌时间占比和流式多处理器利用率。GPU 繁忙时仍可能有许多多处理器空闲。 |
| `mem`、`vram` | 显存控制器利用率和显存占用率。已加载的模型在请求间隔也会占用显存。 |
| `used`、`total` | 已用显存和总显存，单位为 MiB。按 **F5** 查看 [GPU 进程](../processes.md)。 |
| `enc`、`dec` | 视频编码和解码引擎利用率。 |
| `pclk`、`mclk` | 当前核心和显存频率，单位为 MHz。 |
| `rxpci`、`txpci` | GPU 通过 PCIe 接收和发送数据的速率，单位为 MiB/s。 |

## 检查功率和频率限制 {#check-power-and-clock-limits}

```sh
ai-z dmon -s pcbrvfla -c 5 -d 1 --csv
```

比较 `pwr` 与 `limit`，同时观察 `pclk` 和 `gtemp`。组 `r` 以纳秒为单位报告因各种限制而降频的累计时间。如果 `pwrcap` 在一秒内增加 250,000,000，说明功率限制生效了 250 毫秒。温度相关计数器可能重叠，请勿相加。跳过计数器重置的区间。

要计算能耗，请用同一 GPU 的两次 `energy` 读数之差除以 1000，得到焦耳数。比较 `avgpwr` 和 `instpwr` 可以了解短时峰值对平均功率的影响。

驱动和 GPU 型号决定哪些 [DMON 组](../cli.md#gpu-monitoring)能返回读数。短横线表示缺少读数。在仪表板上依次按 **3** 和 **V** 查看哪些列已有读数。
