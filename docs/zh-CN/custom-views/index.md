# 自定义视图

AI-Z 默认打开 **System Overview**。按 `1` 返回概览，`2` 打开 Timelines，`3` 打开 H. Bars，`4` 打开 Custom。通过 `--view` 传入的文件会直接打开。

## 跟踪单块 GPU {#follow-one-gpu}

多 GPU 系统中，按 `Tab` 从 **All GPUs** 依次切换到各设备，再回到 **All GPUs**。本次会话的三个内置仪表盘和 **Processes** 共用该选择。至少有两块 GPU 时才显示选择器。自定义 JSON 仪表盘保留各自的设备绑定。

| 视图 | 选中 GPU 后的变化 |
| --- | --- |
| `1` System Overview | 标记指向该行。可对比各设备的负载、已用和可用显存、功耗与温度。 |
| `2` Timelines | GPU 图表使用所选设备的样本。主机指标和模型服务器仍各自显示。 |
| `3` H. Bars | 在 **All GPUs** 下对照各卡实时条形图，或选一块卡单独查看。只有一块卡时自动展开。 |
| `F5` Processes | 列表只显示该 GPU 的进程。按 `G` 取消设备选择并加入 CPU 进程。 |

在 **All GPUs** 中，**Total PCIe** 只汇总提供分方向流量的设备。合并的 RX+TX 单独成行，系统级计数器标为 **System PCIe**。

## 查看指标变化 {#inspect-a-change}

**Timelines** 默认显示 **Activity**。每块 GPU 左侧列出读数，沿 **Usage** 和 **SM** 向右可找到历史曲线。两图刻度均为 0–100%，最新样本位于右端。短线连接读数和图表。实线分隔设备，虚线分隔同一设备的图表。空间紧张时用下划线分隔相邻图表，保留完整高度。

左列显示各 GPU 当前 PCIe 代际和通道数。**RX** 表示 GPU 接收流量，**TX** 表示发送流量。波浪号（～）标记估算值。驱动只报告合计速率时显示 **RX+TX**。暂停并移动光标可查看选定时刻的链路和流量。空间允许时还显示显存、温度、功耗和频率。

**Usage** 表示 GPU 的繁忙程度。支持 [SM 利用率](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html)的 NVIDIA 设备上，**SM** 表示忙碌的流式多处理器占比。每个 SM 包含一组着色器核心。即使只用少数组，GPU 也可能很忙。没有计数器时显示 **SM N/A**，使用率图占满高度。

**CPU** 框中 **Usage** 和 **Hottest Core** 共用时间线。常规颜色显示总使用率，红色延伸到最忙逻辑 CPU 的使用率。例如总使用率 25%、最忙核心 80% 时，红段从 25% 到 80%，分界按终端行取整。暂停并移动光标可读取同一时刻的两个百分比。下方 **RAM** 行显示该时刻的已用和总内存。空间允许时，**Avg** 和 **Peak** 显示 CPU 总使用率统计。

在 **Activity** 中，GPU 共用上半区，**CPU** 和 **I/O** 平分下半区。80×24 单 GPU 时分别占 10、5、5 行。多 GPU 时优先保证各图所需空间，展开四块 GPU 即占满第一页。按 `Page Down` 查看 CPU、I/O 或更多模型服务器。

**I/O** 中 **Disk Read** 位于 **Disk Write** 上方，两图共用刻度。点表示零，空白表示缺样。按 `V` 启用 **Net RX** 和 **Net TX**，再按 `S` 添加网络历史。在 **Activity** 按一次 `T` 返回 **Saved** 图表。

按 `3` 切换到 **H. Bars**，在相同的设备框中查看当前值。条形图共用百分比刻度。速率、温度和频率的满格值见 **Scale**。未填充的点线表示零，缺失值仅显示 **N/A**。暂停 Timelines 时 H. Bars 仍实时更新。

在 **Activity** 预设下，驱动提供数据且空间足够时，GPU 框会增加内存控制器（**MCtrl**）、编码器（**Enc**）和解码器（**Dec**）活动条。只报告视频总活动率的设备显示一条 **Video**。

**CPU** 框汇总总使用率、最忙核心、内存和各核心仪表。RAM 条显示占用率。三个内置仪表盘按操作系统报告的容量，以十进制 GB 显示已用及总内存。**I/O** 框将磁盘读写、网络接收（**Net RX**）与发送（**Net TX**）各配成一组。每组共用按历史最高速率确定的刻度，便于比较方向。小速率用 KB/s。80×24 有四块 GPU 时按 `Page Down` 查看 CPU 和 I/O。

在任一视图用 `↑` 和 `↓` 选择设备，按 `Enter` 折叠或展开。实时模式下 `←` 折叠，`→` 展开。会话中各设备独立保留状态，切换预设或筛选 GPU 也不变。设备框高于屏幕时，方向键先滚动框内指标再移到下一设备。Page Up 和 Page Down 翻页。

按 `Space` 暂停显示，用 `←` 和 `→` 逐次采样移动，对照各图同一时刻的读数。暂停时最新样本位于 `0s`。按 `Space` 恢复实时显示。查看历史时仍继续采样。

- 按 `[` 缩小、`]` 放大，在 30、60、300 秒间切换。按 `0` 恢复由 **F4** 中的历史长度和采样间隔决定的时长。缩放不影响采样率。`+` 加快采样，`-` 减慢。
- H. Bars 的逻辑 CPU 网格跨页时，Page Up 和 Page Down 优先在网格内翻页。终端不足 42 列时，网格在设备框上方占满宽度。用方向键切换到其他设备。
- 在 H. Bars 按 `M` 可循环显示全部逻辑 CPU、最多四个最忙核心或精简摘要。核心 ID 按硬件顺序排列。
- 按 `T` 循环切换下列预设。Timelines 和 H. Bars 共享活动预设、所选设备及折叠状态。**Saved** 采用各自的视图设置。依次按 `V` 和 `S` 保存当前视图并显示 **Saved**。

| 预设 | 对比内容 |
| --- | --- |
| Activity（默认） | GPU 使用率和 SM 活动、CPU 使用率和最忙核心、磁盘读写，以及启用时的实时生成速度。H. Bars 还显示显存、内存和网络活动。 |
| Saved | 自行配置的图表，可加入频率、显存、功耗和温度历史 |
| Inference | 生成和提示词处理速率、可用时的队列深度、GPU 负载、内存控制器活动及功耗 |
| Training | GPU 负载和 PCIe 流量，以及 CPU 平均值、最忙核心、内存与磁盘读取 |
| Thermal | GPU 温度、热点、功耗、频率及可用的降频信息 |

每项指标旁显示最新值或光标处的值。较高的框还可显示统计与刻度。**Avg** 统计可见时段，**Peak** 使用 **V → Charts** 设置的峰值时长，以右端为终点。两者均忽略缺失值。

每列代表的时长由当前缩放和终端宽度决定。宽图上一个读数可跨多列。多次采样落在同列时按设置显示最大值或平均值。新数据会改变最右列，已完成的列保留全部样本直到移出左端。即使边界在列内，**Avg** 和 **Peak** 也按精确时间计算。光标始终指向单次采样。基线上的点表示零，空白表示缺样，**N/A** 表示数据不可用。

空间足够时 **Scale** 显示范围。百分比为 0–100%。功耗采用 GPU 报告的上限，否则初始为 0–300 W。温度、热点、核心和显存频率的默认显示范围分别为 0–100 °C、0–125 °C、0–3,000 MHz 和 0–14,000 MHz。切换为华氏度仅改变标签，高度不变。

速率和队列大小以各自历史最高值为基准。范围按需逐级扩大，峰值移出或缩放时保持不变。

## 配置当前视图 {#configure-this-view}

在仪表盘顶部按 `V`。用方向键移动并改值，空格切换选项，Tab 切换区域。宽终端在设置旁显示实时预览。按 `S` 保存，`Esc` 放弃修改。按 `D` 恢复当前视图默认值，再按 `S` 保存。

System Overview 随终端大小调整。多出的行显示 GPU 负载历史、较大的 CPU 和 I/O 图，能放下完整网格时还显示各核心仪表。屏幕较矮时网络图简化为实时速率。概览按时间分组，沿用 Timelines 的 Max 或 Avg 设置及速率刻度。图越窄，每列可能包含越多读数。暂停或缩放 Timelines 时，概览仍按 **F4** 设置的时长实时更新。

在 **System Overview** 设置中可隐藏面板，按 CPU 或 RAM 排列进程。**Top processes → Rows** 设为 **Automatic** 最多显示 32 个进程，也可指定固定数量。调整窗口大小不影响保存的设置。Timelines 和 H. Bars 各有独立的指标列表。Timelines 另有图表和峰值设置。

自定义视图按 JSON 布局生成控件。给行或列加标题即可成组隐藏组件。重复布局的各设备共享设置。列数是上限，窄终端可纵向堆叠。AI-Z 将偏好写入 `config.ini`，保留 JSON 文件原样。每次导入的副本各有设置，同名也互不影响。

按 `F4` 或 `C` 打开应用设置，调整采样、指标颜色、温度单位、语言和推理数据源。启动时显式指定的 `--lang` 或 `AI_Z_LANG` 优先于已保存的语言。

在 **Appearance** 下选中 **Color theme**，按空格预览 **Colorful**。CPU 图为蓝色，GPU 为绿色，内存为紫色，收发流量分别为青色和粉色。按 `S` 将主题用于所有视图，按 `Esc` 取消。默认为 **Classic**。

## 使用编程助手 {#use-a-coding-assistant}

[编程助手指南](../assistants.md)提供可复制的请求示例，用于检查监控数据、起草仪表盘或更改偏好设置。

按 `F4` 打开 **Config**。在设置下方的 **Use AI-Z with your coding assistant** 区域点击 **P Copy AI prompt** 或按 `P`。将文本粘贴到能访问同一机器的 Claude Code、Codex、Copilot 等助手中，附上类似下面的请求。

> 创建名为 Training 的仪表盘，包含 CPU 历史和每块 GPU 的显存条。验证后将其设为当前 Custom 视图。

提示词会指明正在运行的可执行文件和读取内置指南的方法。剪贴板中不含设置或监控数据。助手需要执行本地命令的权限，修改时还需写文件的权限。外部编辑后重启 AI-Z，按 `4` 打开所选仪表盘。

剪贴板不可用时，使用监控时的同一可执行文件运行 `ai-z --agent prompt`，复制输出。Linux 支持 `wl-copy`、`xclip`、`xsel` 或接受 OSC 52 剪贴板请求的终端。

| 命令 | 提供的内容 |
| --- | --- |
| `ai-z --agent guide` | 带可运行示例的独立 `SKILL.md`，可保存到助手技能目录下的 `ai-z/SKILL.md`。 |
| `ai-z --agent paths` | 当前账户的配置文件和用户视图目录的 JSON。 |
| `ai-z --agent defaults` | 当前构建的默认设置。 |
| `ai-z --agent schema` | 仪表盘 JSON 架构和可用指标 ID。 |
| `ai-z --check-view FILE` | 仪表盘验证结果，出错时返回非零退出码。 |
| `ai-z --snapshot` | 本机监控数据的一份 JSON 样本。 |

## 预览和导入 {#preview-and-import}

1. 按 `4` 打开 Custom。再按 `4` 或 `Enter` 打开选择器。
2. 高亮视图后按 `4` 预览。用 `Left` 和 `Right` 浏览，按 `Enter` 保存并打开，或按 `Esc` 直接返回。
3. 在 Custom 或选择器按 `I`，粘贴本地 JSON 路径或 HTTPS 直链（如 GitHub **Raw** 链接）。AI-Z 验证文件并保存本地副本。按 `Enter` 选中导入的仪表盘，之后可离线使用。

按 `5` 循环切换自定义仪表盘。本次会话中 `4` 返回上次浏览的仪表盘。选择器会跨重启记住明确选中的视图。

## 制作仪表盘 {#make-a-dashboard}

将以下内容保存为 `dashboard.json`。

```json
{
  "version": 1,
  "title": "CPU and Memory",
  "layout": {
    "type": "column",
    "children": [
      { "type": "timeline", "label": "CPU load", "metric": "cpu.usage" },
      { "type": "bar", "label": "RAM used", "metric": "ram.usage" }
    ]
  }
}
```

运行 `ai-z --view dashboard.json` 即可预览，无需导入。加 `--debug` 可使用模拟数据。分享时可发送 JSON 文件或提供 HTTPS 直链。

GPU Fleet 分开显示内存控制器活动率（`gpu.memory.activity`）和显存占用率，还提供显存频率（`gpu.memory.clock`，MHz）和 PCIe 吞吐量（`gpu.pcie.rx`、`gpu.pcie.tx`，MB/s）。这些指标都支持 `value` 和 `timeline`，内存活动率还支持 `bar`。

## LLM 推理 {#llm-inference}

**System Overview**（`1`）显示检测到的服务器，**Timelines**（`2`）显示生成速度。用 `V` 可分别在两个已保存布局中隐藏推理信息。System Overview 可滚动，小终端也能查看所有服务器。运行 `./build/ai-z --debug` 可体验模拟服务器，无需连接真实服务器。

生成图显示 **server throughput**，按每秒 token 数汇总并发请求。约每秒采样一次。首次采样、任务集变化、计数器缺失或重置时，计算出速率前会留空。llama.cpp 空闲槽位显示 0。短请求可能在两次采样间完成，**Last** 显示已完成请求报告的速度。

### 发现服务器 {#finding-servers}

Linux 上，AI-Z 每五秒检查一次当前用户的进程，将监听套接字与支持的推理服务器匹配。对监听回环或所有接口的本地服务，通过回环地址连接。各服务器有独立历史，停止后面板消失，重启后重新记录。

| 引擎 | 读数 |
| --- | --- |
| [llama.cpp](https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md) | 从 `llama-server` 的 `/slots` 采集生成速度、活跃槽位，以及可用的提示词处理和上下文数据。启用 `--metrics` 后，`/metrics` 还提供延迟请求和近期吞吐量。 |
| [vLLM](https://docs.vllm.ai/en/stable/usage/metrics/) | 从 `/metrics` 读取 token 速率、运行和排队请求数、KV 缓存使用率及各间隔内新增观测的平均首 token 延迟（TTFT）。 |
| [Ollama](https://docs.ollama.com/api/ps) | `ollama serve` 通过 `/api/ps` 提供已加载的模型。该端点没有实时 token 计数器，面板仅显示模型信息。 |
| 其他 Prometheus 导出器 | 输入服务器 URL 和生成或提示词计数器的准确名称，也可同时填写两者。AI-Z 将各标签组的变化量求和再除以经过时间。请使用累计 token 计数。 |

### 设置与日志 {#settings-and-logs}

打开 **F4 → Inference**。用方向键选择，空格或 Enter 更改。Enter 应用文本，Ctrl+U 清空，Esc 取消编辑，**S** 保存设置。

- **Monitoring** 控制所有推理轮询，**Local discovery** 控制 Linux 进程扫描。若只监控手动来源，关闭自动发现。
- **Server URL** 可添加 HTTP(S) 基础 URL，如 `http://127.0.0.1:8000`。适用于已发布的容器端口、其他用户的服务、远程主机或 Windows。请使用可信端点。AI-Z 发送短超时只读请求，绕过代理且不跟随重定向。拒绝内嵌凭据、查询或片段的 URL，不支持需要身份验证的端点。
- **Read timing logs** 启用已完成的 llama.cpp 请求计时和 vLLM 最近一对吞吐量均值。Linux 上会检查打开的 `--log-file`、stderr/stdout 重定向到的普通文件和服务的 systemd 日志。访问日志需读取权限和可选运行库 `libsystemd.so.0`。首次最多搜索 512 条匹配日志或 128 KiB 文件内容。AI-Z 仅保留数值计时，不读取终端或管道输出。
- **Timing log path** 接受包含 llama.cpp 或 vLLM 计时行的普通文件。可单独使用或搭配服务器 URL。容器可提供导出的日志文件。AI-Z 不访问 Docker 套接字。
- **Generation counter** 和 **Prompt counter** 将手动配置的 Prometheus 端点映射到两个实时 token 速率。内置引擎请留空。

自定义仪表盘只控制展示，不能指定服务器 URL、选择本地文件或启用监控。

### 自定义组件 {#custom-widgets}

添加 `{ "type": "inferencePanel" }` 可显示与 System Overview 相同的面板，无来源时自动隐藏。自定义布局使用 `llms` 重复块。在重复块外，`llm.*` 读取第一台服务器。

```json
{
  "version": 1,
  "title": "Inference",
  "layout": {
    "type": "repeat",
    "source": "llms",
    "item": {
      "type": "column",
      "children": [
        { "type": "value", "label": "Model", "metric": "llm.model" },
        { "type": "timeline", "label": "Generation", "metric": "llm.generation" },
        { "type": "value", "label": "Last prompt", "metric": "llm.lastPrompt" }
      ]
    }
  }
}
```

| 指标 | 组件 | 含义 |
| --- | --- | --- |
| `llm.engine`, `llm.model`, `llm.source` | `value` | 服务器类型、模型名及可用来源 |
| `llm.generation`, `llm.prompt` | `value`, `timeline` | 采样间隔内每秒输出和提示词 token 数 |
| `llm.lastGeneration`, `llm.lastPrompt` | `value` | 最近记录的速率或 llama.cpp 吞吐量（tok/s） |
| `llm.active`, `llm.queued` | `value` | 运行中和等待中的请求数 |
| `llm.ttft` | `value` | 最近间隔的平均首 token 延迟（毫秒） |
| `llm.kv.usage` | `value`, `bar` | 提供数据的各 vLLM 引擎的 KV 缓存平均使用率 |
| `llm.context.used`, `llm.context.size` | `value` | 活跃 llama.cpp 槽位缓冲区中的 token 数及总容量 |

## 视频活动 {#video-activity}

添加 `{ "type": "gpuVideoBars" }` 获得与 GPU Fleet 相同的视频条。在 `gpus` 重复块内，各卡独立选择显示方式。块外使用第一块 GPU。

- 只提供视频总活动率的 Radeon 显示一条 **Video (VCN)**，空闲为 0% 时也显示。
- 支持独立利用率的 GPU（如部分 NVIDIA 显卡）分别显示 **Encoder** 和 **Decoder**。不可用时显示 `N/A`。

指定计数器时，将 `gpu.encoder.usage`、`gpu.decoder.usage` 或 `gpu.video.activity` 搭配 `value`、`bar` 或 `timeline` 使用。AI-Z 不会把合计值复制到独立计数器。在 H. Bars 和 Timelines 中，此类 Radeon 启用编码或解码任一项就会显示可用的合计值。

## GPU 板载传感器 {#gpu-board-sensors}

打开 **GPU Fleet**，或在仓库根目录运行 `./build/ai-z --view examples/views/gpu-fleet.json`。向下滚动到 **Board sensors**。以下指标均可在 `gpus` 重复块中使用。缺失样本在时间线上留空，空闲时的零值仍会绘制。

| 指标 | 组件 | 含义 |
| --- | --- | --- |
| `gpu.clock` | `value` | 图形频率（MHz） |
| `gpu.temperature.hotspot`, `gpu.temperature.memory` | `value`, `timeline` | 结点和显存温度（°C） |
| `gpu.power.limit` | `value` | 当前功耗上限（W） |
| `gpu.voltage` | `value`, `timeline` | 图形电压（mV） |
| `gpu.fan.rpm` | `value`, `timeline` | 风扇转速（RPM） |
| `gpu.fan.usage` | `value`, `timeline`, `bar` | PWM 占空比（%） |
| `gpu.gtt.used` | `value`, `timeline` | 通过 GPU 图形地址转换表使用的系统内存（GiB） |
| `gpu.gtt.total` | `value` | GTT 容量（GiB） |
| `gpu.video.activity` | `value`, `timeline`, `bar` | 多媒体引擎总活动率（%） |
| `gpu.throttled` | `value` | 固件是否报告任何降频标志 |
| `gpu.ecc.correctable`, `gpu.ecc.uncorrectable`, `gpu.ecc.deferred` | `value` | 报告的 ECC 错误数 |

Linux 上 AMD SMI 可用时提供设备 ECC 错误总数，回退到 sysfs 时仅统计内存控制器。降频原因多样，单凭标志不能判定过热。按 **F5** 查看各进程的图形和计算活动、显存及 GTT。详见 [Linux 上的 AMD 支持](../amd-linux.md)。

## PCIe 读数 {#pcie-readings}

GPU Fleet 显示各卡协商的链路和实际流量。例如 Gen4 x16 每方向理论带宽为 31.5 GB/s。即使 GPU 没有传输数据，链路也可能保持该速度。

| 指标 | 组件 | 含义 |
| --- | --- | --- |
| `gpu.pcie.link` | `value` | 当前代际和通道数，如 Gen4 x16 |
| `gpu.pcie.capacity` | `value` | 当前链路速度下的理论单向带宽（GB/s） |
| `gpu.pcie.rx`, `gpu.pcie.tx` | `value`, `timeline` | GPU 接收和发送的流量（MB/s） |
| `gpu.pcie.total` | `value`, `timeline` | 双向合计流量（GB/s） |
| `gpu.pcie.status` | `value` | 可用计数器、估算状态或无法获取流量的原因 |

Linux 上优先使用 AMD GPU 固件的链路读数，其次使用 PCI 设备的当前速度和宽度。虚拟机中两者可能不同。流量字段取决于驱动和显卡。

- **Estimated RX/TX** 使用 Linux 的 [`pcie_bw` 计数器](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw)。AI-Z 用一秒内的数据包数量乘以最大有效载荷大小。小包可能导致高估。
- **Combined only** 表示固件以整数 GB/s 报告瞬时带宽。这些 Instinct GPU 请用 `gpu.pcie.total`。RX 和 TX 仍为 `N/A`。
- **No traffic counters** 表示未找到支持的读数，例如使用 `gpu_metrics` v1.3 且无 `pcie_bw` 的 Radeon AI PRO R9700。仍可能显示链路和容量。

RX 和 TX 组件沿用 AI-Z 的 MB/s 定义，每 MB 为 1,048,576 字节。容量和总量使用十进制 GB/s。求和时先把 RX 和 TX 换算为十进制 GB/s。

在 Timelines 和 H. Bars 中，启用任一 PCIe 方向也会为没有独立计数器的设备显示合计速率或诊断信息。分方向总量只统计分别报告 RX 和 TX 的 GPU。

支持的 NVIDIA GPU 使用 NVML，Linux 上支持的 Intel GPU 使用 Level Zero Sysman。Intel 需要构建时具备 Level Zero 头文件（Ubuntu 上不用 vcpkg 时为 `libze-dev`），并安装 Intel Level Zero 驱动。若 Intel 计数器仅限 root 读取（如使用 Xe 驱动的 Arc Pro B60），请明确使用 `sudo` 运行可信的 AI-Z 构建。例如，在仓库根目录执行以下命令。

```sh
sudo ./build/ai-z --view examples/views/gpu-fleet.json
```

无需额外服务或安装 `xpu-smi`。AI-Z 不会自行提权，读不到计数器时组件显示 `N/A`。

## 预设和架构定义 {#presets-and-schema}

- [Compute Grid](../../../examples/views/compute-grid.json) 显示 CPU、RAM、GPU 和功耗时间线。
- [GPU Fleet](../../../examples/views/gpu-fleet.json) 为每块 GPU 显示一张卡片。
- [System Overview](../../../examples/views/system-overview.json) 包括 LLM 推理、CPU、内存、I/O 和主要进程。
- [Compact Meters](../../../examples/views/compact-meters.json) 显示各核心条形图和简短的 GPU 摘要。

将 [JSON 架构文件](../../../examples/views/view.schema.json)与下载的预设放在同一目录，可在编辑器中进行验证。请大模型起草视图时，提供该架构文件和 [AI-Z 自定义视图技能](https://github.com/ai-z/ai-z/blob/master/.github/skills/ai-z-custom-views/SKILL.md)。
