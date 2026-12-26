# 监控

在运行任务的同时启动 `ai-z`。先在 **System Overview** 查看哪些设备繁忙，再切换到 **Timelines** 查看何时发生变化。

[![使用模拟数据的系统概览，左侧为 GPU、CPU 和磁盘时间线，右上为 DMON 采样记录，右下为 GPU 使用率最高的进程](../../screenshots/overview.png)](../../screenshots/overview.png)

## 选择仪表盘 {#choose-a-dashboard}

| 按键 | 视图 | 用途 |
| --- | --- | --- |
| **1** | System Overview | 对照 GPU、CPU 和磁盘活动与 PCIe 流量，找出 GPU 使用率最高的进程。 |
| **2** | Timelines | 对比 GPU 使用率与着色器活动的变化。按 **T** 查看已保存的图表。 |
| **3** | DMON | 逐行查看 GPU 采样。用 **←** 和 **→** 切换列，用 **↑** 和 **↓** 浏览历史。 |
| **4** | Custom | 选择 H. Bars 或已安装的[自定义视图](custom-views/index.md)。在 **F4 → 外观** 中设置默认视图。 |

按 **F2** 打开[硬件](hardware.md)，**F3** 打开[基准测试](benchmarks.md)，**F4** 打开 Config，**F5** 打开[进程](processes.md)。按 **Esc** 退出面板。

多 GPU 机器上按 **Tab** 选择设备。按 **2** 看历史，**3** 看采样表格，**F5** 看相关进程。反复按 **Tab** 直到出现 **All GPUs** 即可取消选择。[各视图的操作方法](custom-views/index.md#follow-one-gpu)。

## 对照实时条形图和时间线 {#compare-live-bars-and-timelines}

左侧每个设备各有一个读数框，向右看可找到相应的时间线。按 **↑** 或 **↓** 选择设备，按 **Enter** 折叠或展开。实时显示时，**←** 折叠，**→** 展开。

在 Custom（**4**）中选择 H. Bars，按 **M** 切换 CPU 仪表模式。Timelines 和 H. Bars 共享预设、GPU 选择和折叠状态。在 H. Bars 中，**CPU** 下显示内存，**I/O** 下显示磁盘和网络流量。**Scale** 列表示满格值。磁盘读写共用一个刻度，网络收发共用另一刻度。

在 Timelines 中按 **Space** 暂停显示，用 **←** 或 **→** 查看同一采样时刻的所有图表。后台继续采样。再按 **Space** 回到最新数据。按 `[` 或 `]` 调整显示时长，按 **0** 重置。

默认的 **Activity** 预设在支持的 NVIDIA 设备上对照 GPU 使用率和 **SM** 活动。**SM N/A** 表示驱动未单独提供该指标。Timelines 上半屏由 GPU 共享，下半屏分给 **CPU** 和 **I/O**，便于对照 GPU 使用率下降与磁盘读写峰值。按 **V**，启用 **Net RX** 和 **Net TX** 后按 **S**，可加入网络历史。在 80×24 终端，四块 GPU 占满第一页。按 **Page Down** 查看 CPU、I/O 和其他设备。

按一次 **T** 查看已保存的图表。继续按可依次切换到 [Inference、Training、Thermal](custom-views/index.md#inspect-a-change)，再回到 **Activity**。

Timelines 的 CPU 条中，红色部分从总使用率延伸到 **Hottest Core**。红段较长可能表示系统整体空闲但有一个线程满载。切到 H. Bars 找出繁忙的逻辑 CPU。

在 GPU **Usage** 时间线上，如果 **PCIe** 链路使用率高于 GPU 使用率，红色部分会延伸到该百分比。留意 GPU 使用率下降时出现的红色尖峰。在 **Activity** 中按 **Space**，把光标移到尖峰处，查看 RX、TX 和链路速率，排查数据传输是否拖慢了工作负载。详见 [AI-Z 如何计算 PCIe 负载](custom-views/index.md#inspect-a-change)。

在 **V** 中启用 GPU 显存和内存活动指标。模型可能占用大部分显存，而内存控制器仍空闲。空白表示该时段缺少样本，零表示测得的活动量为零。

## 监控 LLM 推理 {#monitor-llm-inference}

1. 用自己的 Linux 账户启动本地 llama.cpp、vLLM 或 Ollama 服务器。AI-Z 约每五秒检测一次。运行 `ai-z --debug` 可体验模拟的 llama.cpp 服务器。
2. 打开 System Overview 或 Timelines。发送一个持续数次采样的请求。**Generation** 显示所有活跃请求每秒输出的 token 总数。有计时数据时，**Last** 还能显示已完成的短请求的速度。
3. 对照生成速度和 GPU 活动。如果服务器提供相关指标，检查排队请求数和 KV 缓存用量。在 Processes 搜索模型可查看匹配的本地 PID。

Ollama 仅提供已加载模型的信息。Windows、已发布端口的容器或远程服务器需在 **F4 → Inference** 中填写可信的基础 URL，按 **S** 保存。端点和计数器见[推理数据源与日志](custom-views/index.md#llm-inference)。

## 更改设置 {#change-settings}

按 **V** 配置当前视图。例如，在 Timelines 加入磁盘读取和 GPU 活动，让 H. Bars 专注于 CPU 核心。用方向键和空格编辑，Tab 切换区域，**S** 保存，**Esc** 取消。

按 **F4** 设置全局选项，包括采样间隔、历史长度、Classic 或 Colorful 主题、温度单位以及英语或简体中文。默认间隔 500 ms，120 个样本约覆盖一分钟。模型服务器等数据源有自己的更新周期。
