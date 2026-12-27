# 硬件

比较结果前，按 **F2** 或 **W** 查看机器配置。也可直接打印硬件报告。

```sh
ai-z --hardware
```

## 查看设备 {#inspect-a-device}

Hardware 默认打开 **Details**，包括标为不可用的字段。按 **D** 切换到 **Summary**，再按一次返回 **Details**。

用 **↑** 和 **↓** 导航，宽屏可用 **←** 和 **→** 切换列。按 **Space** 或 **Enter** 折叠分区，**R** 重新检测。

检查 CPU 物理核心数、逻辑核心数、缓存大小和指令集。GPU 可先看型号、显存、驱动和 PCI 地址。多 GPU 机器上，不同后端的设备序号可能不同，可用 PCI 地址跨工具匹配设备。

## GPU 规格 {#gpu-specifications}

实时读数和驱动要求见 [Intel GPU](gpus/intel.md)、[AMD GPU](gpus/amd.md) 和 [NVIDIA GPU](gpus/nvidia.md)。

支持的 NVIDIA 驱动可提供架构、最高频率、显存总线位宽、L2 缓存和 PCIe 链路上限。部分桌面 GeForce RTX 还显示 Tensor Core 和 RT Core 代际、显存类型及 AV1 支持情况。具体字段取决于型号和驱动。

在 Linux 上，AMD 显卡可显示 GPU 架构（如 `gfx1201`）、计算单元数、显存类型和厂商、显存总线位宽、L2 和 L3 缓存、频率上限、功率限制、PCIe 链路速率、VBIOS 和 AV1 支持情况。AI-Z 从 AMD 驱动读取这些信息，若 AMD SMI 可用，还会从中获取数据。在 Windows 上，ADLX 可提供架构、驱动版本、显存类型、峰值带宽、PCIe 链路和 VBIOS 信息。具体字段取决于显卡、驱动和访问权限。

Intel GPU 详情可包含 Sysman 提供的型号和驱动版本、分块和执行单元数量、显存总线位宽和通道数、GPU、媒体和显存的最高频率，以及当前和最大 PCIe 链路规格。AI-Z 按 PCI 地址匹配这些数据。

在使用 `i915` 驱动的 Linux 系统上，硬件页面还会直接从 DRM 和 sysfs 读取该 GPU 的执行单元、切片和子切片数量、引擎类别、核心频率上下限以及内存区域。集成 GPU 可以显示 **Shared system RAM**（共享系统内存）。应用可用的容量会发生变化。

| 指标 | 解读 |
| --- | --- |
| 当前 PCIe 链路 | 协商的代际和通道数。空闲时若降速，请在传输时复查。 |
| 最大 PCIe 链路 | 驱动报告的上限。实际链路可能受插槽布线等系统因素限制。 |
| 峰值带宽（估计） | 基于显存规格的理论值。可与实测的[显存带宽](methodology.md#vram-bandwidth)对比。 |
| AI 能力 | 已知的 Tensor Core 原生输入格式。基准测试内核使用不同的指令组合。 |
| 模拟执行的测试 | 本次会话中在此 GPU 上通过模拟成功运行的测试。 |

## 缺少读数 {#missing-readings}

传感器不可用可能与驱动、权限或构建选项有关。对照 `ai-z --snapshot`、[DMON 传感器](custom-views/index.md#gpu-board-sensors)和 [AMD Linux 指南](amd-linux.md)。Windows 显卡诊断见[命令行参考](cli.md#windows-diagnostics)。

检测到的 NPU 即使没有对应的基准测试也能出现在报告中。基准测试仅比较 CPU 和 GPU。
