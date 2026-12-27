# AI-Z 文档

在 Windows 11 x64 上，`ai-z` 打开**实验性图形界面**。在 Windows 终端中，`ai-z dmon` 持续输出 GPU 指标，`ai-z benchmark` 运行基准测试。终端仪表盘及其快捷键适用于 Linux。

## 快速入门 {#quick-start}

在 Linux 上运行 `ai-z --version` 查看已安装的版本。文档默认显示最新正式版的内容。使用页面顶部的版本菜单可切换到指定版本，也可选择 `master` 查看开发中的最新改动。

[安装 AI-Z](installation.md) 后，在终端运行 `ai-z` 查看本机状态。在 Linux 上，没有运行中的模型时，可以用内置演示体验仪表盘。

```sh
ai-z --debug
```

按 **2** 查看时间线（Timelines），按 **3** 查看 DMON，按 **F5** 查看进程（Processes）。在仪表盘按 **1** 返回系统概览（System Overview）。按 **F1** 查看帮助，按 **Q** 退出。

## 监控工作负载 {#monitor-a-workload}

启动模型，在[时间线](monitoring.md)中对照生成速度与 GPU 活动。显存用尽时，打开[进程](processes.md)查找占用显存的进程 ID（PID）。在[硬件](hardware.md)中核对设备和驱动。

按 **3** 打开 [DMON](custom-views/index.md#preview-and-import)，以表格实时查看 GPU 采样。按 **4** 选择 H. Bars 或已安装的仪表盘，也可查看创建自定义视图的提示词示例。

## 运行基准测试 {#run-benchmarks}

按 **F3** [比较 GPU 后端](benchmarks.md)、测试 CPU 内存带宽或测量主机与 GPU 之间的传输速度。[测试原理](methodology.md)介绍 AI-Z 如何统计运算次数、测量传输耗时并验证结果。

## 连接编程助手 {#connect-a-coding-assistant}

按 **F4** 打开 **Config**，再按 **P**。将提示词粘贴到 Claude Code、Codex 或 Copilot，让它创建自定义仪表盘或汇总本机读数。[编程助手指南](assistants.md)提供了示例和一个只读入门任务。

## 使用 Python API {#use-the-python-api}

[Linux 版 Python 包](python.md)可直接调用 C++ 采集器，便于按训练步或推理耗时记录数值。字段与单位详见 [API 参考](python-api.md)。

```python
import aiz

for gpu in aiz.sample_all_gpus():
    print(gpu.name, gpu.vram_used_gib, gpu.vram_total_gib)
```
