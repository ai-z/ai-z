# 自定义视图

AI-Z 默认打开 **System Overview**。按 `1` 返回概览，`2` 打开 Timelines，`3` 打开 DMON，`4` 打开 Custom。通过 `--view` 传入的文件会直接打开。

## 跟踪单块 GPU {#follow-one-gpu}

多 GPU 系统中，按 `Tab` 从 **All GPUs** 依次切换到各设备，再回到 **All GPUs**。本次会话的概览、Timelines、DMON、H. Bars、LLM、Memory Map 和 **Processes** 共用该选择。至少有两块 GPU 时才显示选择器。自定义 JSON 仪表盘保留各自的设备绑定。

| 视图 | 选中 GPU 后的变化 |
| --- | --- |
| `1` System Overview | 时间线、DMON 采样记录和进程列表会同时切换到所选 GPU。CPU 和磁盘图表仍然可见。 |
| `2` Timelines | GPU 图表使用所选设备的样本。主机指标和模型服务器仍各自显示。 |
| `3` DMON | 设备列表和采样历史仅显示所选 GPU，编号保持不变。 |
| `4` H. Bars | 在 Custom 中选择 H. Bars，查看全部 GPU 或单个设备的实时条形图。 |
| `6` LLM · `7` Memory Map | 筛选本机 GPU 的读数。所选服务器及其日志中的后端保持不变。 |
| `F5` Processes | 列表只显示该 GPU 的进程。按 `G` 取消设备选择并加入 CPU 进程。 |

在 **All GPUs** 中，**Total PCIe** 只汇总提供分方向流量的设备。合并的 RX+TX 单独成行，系统级计数器标为 **System PCIe**。

## 查看指标变化 {#inspect-a-change}

**Timelines** 默认显示 **Activity**。每块 GPU 左侧列出读数，沿 **Usage** 和 **SM** 向右可找到历史曲线。两图刻度均为 0–100%，最新样本位于右端。短线连接读数和图表。实线分隔设备，虚线分隔同一设备的图表。空间紧张时用下划线分隔相邻图表，保留完整高度。

左列显示各 GPU 当前 PCIe 代际和通道数。**RX** 表示 GPU 接收流量，**TX** 表示发送流量。波浪号（～）标记估算值。驱动只报告合计速率时显示 **RX+TX**。暂停并移动光标可查看选定时刻的链路和流量。空间允许时还显示显存、温度、功耗和频率。

在每个 GPU 的 **Usage** 时间线上，如果 **PCIe** 负载较高，红色部分会延伸到该百分比。例如 GPU 使用率为 25%、PCIe 负载为 80% 时，红段从 25% 延伸到 80%。**Avg** 和 **Peak** 仍表示 GPU 使用率的平均值和峰值。设备框较小时，PCIe 百分比显示在图表上方。

每次采样时，AI-Z 取 RX 和 TX 中较高的速率，除以当时链路在该方向上的理论带宽。如果只有 **RX+TX**，则用合计速率除以单向理论带宽的两倍，得到以 `~` 标记的负载下限。叠加显示需要该 GPU 的链路带宽和流量数据。在 Timelines 按 **V**，关闭**图表 → 在 GPU 使用率上叠加 PCIe**，再按 **S** 即可隐藏。单独的 RX 和 TX 图表各有独立开关。

**Usage** 表示 GPU 的繁忙程度。支持 [SM 利用率](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlGpmEnums.html)的 NVIDIA 设备上，**SM** 表示忙碌的流式多处理器占比。每个 SM 包含一组着色器核心。即使只用少数组，GPU 也可能很忙。没有计数器时显示 **SM N/A**，使用率图占满高度。

**CPU** 框中 **Usage** 和 **Hottest Core** 共用时间线。常规颜色显示总使用率，红色延伸到最忙逻辑 CPU 的使用率。例如总使用率 25%、最忙核心 80% 时，红段从 25% 到 80%，分界按终端行取整。暂停并移动光标可读取同一时刻的两个百分比。下方 **RAM** 行显示该时刻的已用和总内存。空间允许时，**Avg** 和 **Peak** 显示 CPU 总使用率统计。

在 **Activity** 中，GPU 共用上半区，**CPU** 和 **I/O** 平分下半区。80×24 单 GPU 时分别占 10、5、5 行。多 GPU 时优先保证各图所需空间，展开四块 GPU 即占满第一页。按 `Page Down` 查看 CPU、I/O 或更多模型服务器。

**I/O** 中 **Disk Read** 位于 **Disk Write** 上方，两图共用刻度。点表示零，空白表示缺样。按 `V` 启用 **Net RX** 和 **Net TX**，再按 `S` 添加网络历史。在 **Activity** 按一次 `T` 返回 **Saved** 图表。

在 Custom（`4`）中选择 **H. Bars**，在相同的设备框中查看当前值。条形图共用百分比刻度。速率、温度和频率的满格值见 **Scale**。未填充的点线表示零，缺失值仅显示 **N/A**。暂停 Timelines 时 H. Bars 仍实时更新。

在 **Activity** 预设下，驱动提供数据且空间足够时，GPU 框会增加内存控制器（**MCtrl**）、编码器（**Enc**）和解码器（**Dec**）活动条。只报告视频总活动率的设备显示一条 **Video**。

**CPU** 框汇总总使用率、最忙核心、内存和各核心仪表。RAM 条显示占用率。System Overview、Timelines 和 H. Bars 按操作系统报告的容量，以十进制 GB 显示已用及总内存。**I/O** 框将磁盘读写、网络接收（**Net RX**）与发送（**Net TX**）各配成一组。每组共用按历史最高速率确定的刻度，便于比较方向。小速率用 KB/s。80×24 有四块 GPU 时按 `Page Down` 查看 CPU 和 I/O。

在任一视图用 `↑` 和 `↓` 选择设备，按 `Enter` 折叠或展开。实时模式下 `←` 折叠，`→` 展开。会话中各设备独立保留状态，切换预设或筛选 GPU 也不变。设备框高于屏幕时，方向键先滚动框内指标再移到下一设备。Page Up 和 Page Down 翻页。

按 `Space` 暂停显示，用 `←` 和 `→` 逐次采样移动，对照各图同一时刻的读数。暂停时最新样本位于 `0s`。按 `Space` 恢复实时显示。查看历史时仍继续采样。

- 按 `[` 缩小、`]` 放大，在 30、60、300 秒间切换。按 `0` 恢复由 **F4** 中的历史长度和采样间隔决定的时长。缩放不影响采样率。`+` 加快采样，`-` 减慢。
- H. Bars 可为每个逻辑 CPU（包括 SMT 线程）单独显示使用率。按 `V` 切换 **CPU 使用率**，可同时显示或隐藏各逻辑 CPU 的仪表和总使用率条。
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

**System Overview** 左侧显示 GPU、CPU 和磁盘时间线。右侧的 DMON 每次采样为每个 GPU 追加一行，显示 GPU 和显存使用率、PCIe 接收和发送速率（或合计速率）、功耗、温度和核心频率。按 **←** 和 **→** 可查看其余列。终端宽度不足 72 列时，面板上下排列。按 **Page Down** 可查看下方的面板。暂停或缩放 Timelines 时，概览仍会实时更新。

**Top GPU processes** 最多显示 4 个进程，终端较矮时显示 3 个。按 GPU 使用率从高到低排序，使用率相同时优先显示显存占用较多的进程。无法获取各进程的 GPU 使用率时，按显存占用排序。按 `V` 可单独开关面板和 DMON 指标或设置行数。在自定义 JSON 中，将 `"sortBy": "gpu"` 添加到 `processTable` 即可使用相同的排序方式。

自定义视图按 JSON 布局生成控件。给行或列加标题即可成组隐藏组件。重复布局的各设备共享设置。列数是上限，窄终端可纵向堆叠。AI-Z 将偏好写入 `config.ini`，保留 JSON 文件原样。每次导入的副本各有设置，同名也互不影响。

按 `F4` 或 `C` 打开应用设置，调整采样、指标颜色、温度单位、语言和推理数据源。启动时显式指定的 `--lang` 或 `AI_Z_LANG` 优先于已保存的语言。

如需采集 [Intel EU 时间占比](../gpus/intel.md#enable-eu-profiling)，请在 **F4 → 采样** 中启用 **Intel EU 性能分析**，按 **S** 保存并重启 AI-Z。

## 选择终端主题 {#choose-a-terminal-theme}

按 `F4`，再按 Tab 跳到**外观 → 配色主题**。按空格或左右方向键预览各个主题。按 `S` 保存并应用到所有视图，按 `Esc` 取消。

默认主题为**东京之夜**（Tokyo Night）。如果之前保存过主题，AI-Z 会继续使用你的选择。其他深色主题有 **Catppuccin 摩卡**、**Gruvbox 深色**、**Nord** 和 **Dracula**。**Rosé Pine 晨曦**使用浅色背景。**经典**和**多彩**保留终端原有的背景。

[![六种终端主题下的 H. Bars，显示同一组模拟 GPU 读数](../../../screenshots/terminal-themes.png)](../../../screenshots/terminal-themes.png)

## 使用编程助手 {#use-a-coding-assistant}

[编程助手指南](../assistants.md)提供可复制的请求示例，用于检查监控数据、起草仪表盘或更改偏好设置。

在 **Custom** 菜单或 **Config**（`F4`）中，点击 **P 复制 AI 提示词** 或按 `P`。Custom 菜单提供设计仪表盘的示例。将提示词粘贴到可以访问同一台机器的 Codex、Claude Code、Copilot 等助手中，再添加具体需求，例如

> 创建名为 Training 的仪表盘，包含 CPU 历史和每块 GPU 的显存条。验证后将其设为当前 Custom 视图。

提示词包含运行中的程序路径和读取内置指南的方法，不包含设置或监控数据。助手需要执行本地命令的权限，修改时还需写文件的权限。安装仪表盘后，按 `4` 打开 Custom，按 `R` 刷新列表。从外部修改配置文件后请重启 AI-Z。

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

按 `3` 打开 **DMON**。表格顶部列出 GPU 编号和名称，每次采样时为每块 GPU 追加一行带时间戳的读数。最新读数显示在底部。按 `F4`，通过**历史采样数**设置保留的采样次数。

- 按 `←` 或 `→` 横向滚动指标列，时间和 GPU 编号保持固定。列范围旁的箭头表示该方向还有更多指标。
- 按 `↑` 或 `↓` 逐行查看历史记录，或按 `Page Up` 和 `Page Down` 翻页。回到底部后，表格会继续自动跟随最新读数。
- 按 `V` 单独选择指标。`Tab` 跳到下一组，按 `Space` 切换当前指标的显示状态，`S` 保存。选择会应用到全部历史记录。

按 `V` 打开设置时，尚无读数的 GPU 指标以灰色的「不可用」（英文界面为 `N/A`）显示，无法切换。交互式 DMON 表格在显示范围内的 GPU 首次报告数值（包括零）时才显示相应列。选择「所有 GPU」时，只要有一张卡报告数值即可。选择单张卡时只看该卡的读数。之后若读数暂时缺失，表格会显示 `-`，本次会话中仍可切换该指标。切换 GPU 会保留已保存的设置。`ai-z dmon` 命令和 CSV 输出会保留所有指定的列。

DMON 使用与 [`ai-z dmon -s all`](../cli.md#gpu-monitoring) 相同的分组。短横线（`-`）表示读数不可用。在 JSON 的重复块外使用 `{"type":"dmon","groups":"all"}`。可按显示顺序用组字母替换 `all`，例如 `baxh` 显示功耗、媒体引擎、额外的板卡和链路传感器以及 AMD 降频周期数。

[![自定义视图菜单，左侧为 H. Bars 和三个用户仪表盘，右侧为编程助手提示词示例](../../../screenshots/custom-menu.png)](../../../screenshots/custom-menu.png)

1. 按 `4` 打开 **Custom** 菜单。用方向键选择 H. Bars 或已安装的视图，按 `Enter` 打开。如果直接打开了某个视图，再按 `4` 返回菜单。
2. 按 `4` 预览选中的视图。用 `Left` 和 `Right` 浏览，按 `Enter` 打开，或按 `Esc` 返回菜单。
3. 在 Custom 或选择器按 `I`，粘贴本地 JSON 路径或 HTTPS 直链（如 GitHub **Raw** 链接）。AI-Z 验证文件并保存本地副本。按 `Enter` 选中导入的仪表盘，之后可离线使用。

按 `5` 循环切换仪表盘。打开或预览视图不会更改默认设置。要指定按 `4` 时打开的页面，请前往 **F4 → 外观 → 默认自定义视图**，用 **←** 或 **→** 选择**菜单**（默认）、**H. Bars** 或已安装的视图。按 **S** 保存。如果保存的视图丢失或无效，AI-Z 会打开菜单。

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

自定义视图可分开显示内存控制器活动率（`gpu.memory.activity`）和显存占用率，还提供显存频率（`gpu.memory.clock`，MHz）和 PCIe 吞吐量（`gpu.pcie.rx`、`gpu.pcie.tx`，MiB/s）。这些指标都支持 `value` 和 `timeline`，内存活动率还支持 `bar`。

## LLM 推理 {#llm-inference}

**System Overview**（`1`）显示检测到的服务器，**Timelines**（`2`）显示生成速度。用 `V` 可分别在两个已保存布局中隐藏推理信息。System Overview 可滚动，小终端也能查看所有服务器。运行 `./build/ai-z --debug` 可体验模拟服务器，无需连接真实服务器。

生成图显示 **server throughput**，按每秒 token 数汇总并发请求。约每秒采样一次。首次采样、任务集变化、计数器缺失或重置时，计算出速率前会留空。llama.cpp 空闲槽位显示 0。短请求可能在两次采样间完成，**Last** 显示已完成请求报告的速度。

### 发现服务器 {#finding-servers}

Linux 上，AI-Z 每五秒检查一次当前用户的进程，将监听套接字与支持的推理服务器匹配。对监听回环或所有接口的本地服务，通过回环地址连接。各服务器有独立历史，停止后面板消失，重启后重新记录。

| 引擎 | 读数 |
| --- | --- |
| [llama.cpp](https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md) | 从 `llama-server` 的 `/slots` 采集生成速度、活跃槽位，以及可用的提示词处理和上下文数据。启用 `--metrics` 后，`/metrics` 还提供延迟请求和近期吞吐量。 |
| [vLLM](https://docs.vllm.ai/en/stable/usage/metrics/) | 从 `/metrics` 读取 token 速率、运行和排队请求数、KV 缓存使用率及各间隔内新增观测的平均首 token 延迟（TTFT）。 |
| Radiance | AI-Z 从 `/metrics` 读取实时解码和预填充计数，建立基线时使用调度器近期的速率。按 **6** 打开 [LLM](../monitoring.md#monitor-llm-inference)，查看缓存容量、前缀复用、草稿接受率和延迟。 |
| [Ollama](https://docs.ollama.com/api/ps) | `ollama serve` 通过 `/api/ps` 提供已加载的模型。该端点没有实时 token 计数器，面板仅显示模型信息。 |
| 其他 Prometheus 导出器 | 输入服务器 URL 和生成或提示词计数器的准确名称，也可同时填写两者。AI-Z 将各标签组的变化量求和再除以经过时间。请使用累计 token 计数。 |

### 设置与日志 {#settings-and-logs}

在 Linux 上打开 **F4 → Inference**。用方向键选择，空格或 Enter 更改。Enter 应用文本，Ctrl+U 清空，Esc 取消编辑，**S** 保存设置。

- **Monitoring** 控制所有推理轮询，**Local discovery** 控制 Linux 进程扫描。若只监控手动来源，关闭自动发现。
- **Server URL** 可添加 HTTP(S) 基础 URL，如 `http://127.0.0.1:8000`。适用于已发布的容器端口、其他用户的服务或远程主机。请使用可信端点。AI-Z 发送短超时只读请求，绕过代理且不跟随重定向。拒绝内嵌凭据、查询或片段的 URL，不支持需要身份验证的端点。
- **Read inference logs** 启用 llama.cpp 请求计时、[内存分布](../monitoring.md#inspect-model-memory)报告和 vLLM 最近一对吞吐量均值。Linux 上会检查打开的 `--log-file`、stderr/stdout 重定向到的普通文件和服务的 systemd 日志。访问日志需读取权限和可选运行库 `libsystemd.so.0`。首次最多搜索 512 条匹配日志或 128 KiB 文件内容。AI-Z 保留数值读数、识别出的后端名称和模型事件，不读取终端或管道输出。
- **Inference log path** 接受包含 llama.cpp 内存或计时报告、或 vLLM 计时记录的普通文件。可单独使用或搭配服务器 URL。容器可提供导出的日志文件。AI-Z 不访问 Docker 套接字。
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
| `llm.kv.usage` | `value`, `bar` | llama.cpp 报告的 KV 缓存使用率，或提供数据的各 vLLM 引擎的平均使用率 |
| `llm.context.used`, `llm.context.size` | `value` | 活跃 llama.cpp 槽位缓冲区中的 token 数及总容量 |

## 视频活动 {#video-activity}

添加 `{ "type": "gpuVideoBars" }` 按设备显示视频条。在 `gpus` 重复块内，各卡独立选择显示方式。块外使用第一块 GPU。

- 只提供视频总活动率的 Radeon 显示一条 **Video (VCN)**，空闲为 0% 时也显示。
- 支持独立利用率的 GPU（如部分 NVIDIA 显卡）分别显示 **Encoder** 和 **Decoder**。不可用时显示 `N/A`。

指定计数器时，将 `gpu.encoder.usage`、`gpu.decoder.usage` 或 `gpu.video.activity` 搭配 `value`、`bar` 或 `timeline` 使用。AI-Z 不会把合计值复制到独立计数器。在 H. Bars 和 Timelines 中，此类 Radeon 启用编码或解码任一项就会显示可用的合计值。

## GPU 板载传感器 {#gpu-board-sensors}

按 `3` 打开 **DMON**，或在仓库根目录运行 `./build/ai-z --view examples/views/dmon.json`。要在自己的布局中显示单项读数，可在 `gpus` 重复块中使用以下指标 ID。时间线会区分缺失样本和实测零值。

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
| `gpu.clients.usage` | `value`, `timeline`, `bar` | 可读取的 Intel DRM 客户端中，最繁忙引擎类别的利用率（%） |
| `gpu.compute.usage`, `gpu.render.usage`, `gpu.copy.usage`, `gpu.media.enhancement`, `gpu.3d.usage` | `value`, `timeline`, `bar` | 各类中最繁忙的引擎或引擎组活动率（%） |
| `gpu.eu.active`, `gpu.eu.stall`, `gpu.eu.idle` | `value`, `timeline`, `bar` | 启用性能分析时的 EU 活动、停顿和空闲时间占比（%） |
| `gpu.memory.bandwidth` | `value`, `timeline`, `bar` | 读写带宽总和占峰值的百分比 |
| `gpu.memory.read`, `gpu.memory.write`, `gpu.xelink.rx`, `gpu.xelink.tx` | `value`, `timeline` | 显存和 Xe Link 吞吐量（MB/s） |
| `gpu.temperature.board`, `gpu.temperature.regulator` | `value`, `timeline` | 板卡和稳压器温度（°C） |
| `gpu.power.package` | `value`, `timeline` | GPU 封装功耗（W） |
| `gpu.energy.package` | `value` | 封装累计能耗（mJ） |
| `gpu.power.burst`, `gpu.power.peak` | `value` | 突发和峰值功率限制（W） |
| `gpu.power.max_limit` | `value` | 可配置的整卡功率上限最大值（W） |
| `gpu.vram.free` | `value` | 可用显存（GiB） |
| `gpu.throttle.reason` | `value` | 报告的 GPU 降频原因 |
| `gpu.memory.offline`, `gpu.ecc.enabled`, `gpu.health` | `value` | 离线显存页数、当前 ECC 模式和设备健康状态 |
| `gpu.throttled` | `value` | 固件是否报告任何降频标志 |
| `gpu.ecc.correctable`, `gpu.ecc.uncorrectable`, `gpu.ecc.deferred` | `value` | 报告的 ECC 错误数 |

Intel GPU 使用 Level Zero Sysman 测量整个设备的引擎利用率。在 Linux 上，[通过 DRM 客户端采样](../cli.md#gpu-monitoring) 时可能遗漏其他用户的负载。

Linux 上 AMD SMI 可用时提供设备 ECC 错误总数，回退到 sysfs 时仅统计内存控制器。降频原因多样，单凭标志不能判定过热。按 **F5** 查看各进程的图形和计算活动、显存及 GTT。详见 [Linux 上的 AMD 支持](../amd-linux.md)。

## PCIe 读数 {#pcie-readings}

DMON 显示各卡协商的链路和实际流量。例如 Gen4 x16 每方向理论带宽为 31.5 GB/s。即使 GPU 没有传输数据，链路也可能保持该速度。

| 指标 | 组件 | 含义 |
| --- | --- | --- |
| `gpu.pcie.link` | `value` | 当前代际和通道数，如 Gen4 x16 |
| `gpu.pcie.capacity` | `value` | 当前链路速度下的理论单向带宽（GB/s） |
| `gpu.pcie.rx`, `gpu.pcie.tx` | `value`, `timeline` | GPU 接收和发送的流量（MiB/s） |
| `gpu.pcie.total` | `value`, `timeline` | 双向合计流量（GB/s） |
| `gpu.pcie.status` | `value` | 可用计数器、估算状态或无法获取流量的原因 |

Linux 上优先使用 AMD GPU 固件的链路读数，其次使用 PCI 设备的当前速度和宽度。虚拟机中两者可能不同。流量字段取决于驱动和显卡。

- **Estimated RX/TX** 使用 Linux 的 [`pcie_bw` 计数器](https://docs.kernel.org/gpu/amdgpu/driver-misc.html#pcie-bw)。AI-Z 用一秒内的数据包数量乘以最大有效载荷大小。小包可能导致高估。
- **Combined only** 表示固件以整数 GB/s 报告瞬时带宽。这些 Instinct GPU 请用 `gpu.pcie.total`。RX 和 TX 仍为 `N/A`。
- **No traffic counters** 表示未找到支持的读数，例如使用 `gpu_metrics` v1.3 且无 `pcie_bw` 的 Radeon AI PRO R9700。仍可能显示链路和容量。

RX 和 TX 使用 MiB/s（每秒 1,048,576 字节）。与旧版标为 MB/s 的读数相比，数值不变。容量和总量使用十进制 GB/s。求和前，AI-Z 先将 RX 和 TX 换算为十进制 GB/s。

在 Timelines 和 H. Bars 中，启用任一 PCIe 方向也会为没有独立计数器的设备显示合计速率或诊断信息。分方向总量只统计分别报告 RX 和 TX 的 GPU。

支持的 NVIDIA GPU 使用 NVML，Linux 上支持的 Intel GPU 使用 Level Zero Sysman。64 位版本内置 API 声明，在运行时加载 Intel Level Zero 驱动。若 Intel 计数器仅限 root 读取（如使用 Xe 驱动的 Arc Pro B60），请明确使用 `sudo` 运行可信的 AI-Z 构建。例如，在仓库根目录执行以下命令。

```sh
sudo ./build/ai-z --view examples/views/dmon.json
```

无需额外服务或安装 `xpu-smi`。计数器不可读时，`ai-z dmon` 命令输出 `-`，单个数值组件显示 `N/A`。

## 预设和架构定义 {#presets-and-schema}

下载 [DMON 示例](../../../examples/views/dmon.json)，修改指标组或添加其他组件。按 `1` 仍可打开 System Overview。

将 [JSON 架构文件](../../../examples/views/view.schema.json)与下载的预设放在同一目录，可在编辑器中进行验证。请大模型起草视图时，提供该架构文件和 [AI-Z 自定义视图技能](https://github.com/ai-z/ai-z/blob/main/.github/skills/ai-z-custom-views/SKILL.md)。
