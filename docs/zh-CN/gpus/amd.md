# AMD GPU

同时查看 GPU 负载、显存压力和温度。AI-Z 会根据可用性使用 AMD SMI、ROCm SMI 和 Linux 驱动文件。Windows 上支持 ADLX 的版本还可以读取其他板卡传感器。

## 检查运行中的负载 {#check-a-workload}

```sh
ai-z dmon -s pucmfb -c 5 -d 1
```

在负载运行期间执行此命令，比较多次采样中同一 GPU 编号的读数。在仪表板上按 **3** 浏览 DMON 历史记录，或按 **F5** 查看 [GPU 进程](../processes.md)。

| 列 | 查看要点 |
| --- | --- |
| `util`、`mem`、`vram` | GPU 利用率、显存控制器利用率和显存占用率。仅凭高占用率难以判断传输速率。 |
| `gtemp`、`hot`、`mtemp` | GPU、结点和显存温度。最热点可能比 GPU 温度读数更高。 |
| `fan`、`rpm` | 风扇控制百分比和实测转速。部分板卡仅报告其中一项。 |
| `pclk`、`mclk`、`pstate` | GPU 频率、显存频率和当前性能状态或策略。 |
| `pwr`、`limit` | 实际功率和设置的功率上限，单位为瓦。 |
| `vid`、`enc`、`dec` | 部分显卡提供综合视频利用率。要分别查看编码和解码利用率，需要独立计数器。 |

## 排查降频 {#investigate-a-clock-drop}

```sh
ai-z dmon -s cpvhx -c 5 -d 1 --csv
```

当 `throt` 为真时，将降频与温度和功率读数对照。在 Linux 上，组 `h` 可显示固件累计计数器。例如，`samples` 增加 1000 且 `ppt` 增加 150，说明 15% 的采样受到封装功率上限的限制。跳过计数器重置的区间。

有关采集来源的回退顺序、JSON 字段、Python 属性和 ROCm 基准测试，请参阅 [Linux 上的 AMD 显卡](../amd-linux.md)。[PCIe 指南](../custom-views/index.md#pcie-readings)介绍了双向合计和估算流量。
