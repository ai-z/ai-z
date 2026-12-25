# 编程助手

用 Claude Code、Codex、GitHub Copilot 等编程助手检查监控数据、创建仪表盘或编辑偏好设置。助手需要能访问运行 AI-Z 的机器上的终端。

## 连接助手 {#connect-your-assistant}

1. 在要监控的机器上启动 AI-Z。按 **F4** 打开 **Config**。
2. 按 **P**，或点击编程助手区域的 **Copy AI prompt**。该区域位于设置左侧，窄终端中位于设置下方。
3. 将提示词粘贴到助手的聊天窗口，附上示例提示词或自己的任务说明后发送。请审核运行命令的请求。

[![Config 左侧显示 Copy AI prompt 按钮和五个示例提示词，右侧为应用设置](../../screenshots/config.png)](../../screenshots/config.png)

复制的提示词会指明可执行文件，并让助手运行 `--agent guide`。剪贴板中不含设置和监控数据。获准执行命令后，助手能读取本地数据。请检查分享内容，尤其是使用远程主机时。

## 尝试只读请求 {#try-a-read-only-request}

将下面的请求附在设置提示词后。如果助手的 PATH 已包含 `ai-z`，也可单独粘贴此示例。

```text
使用我的 AI-Z 可执行文件运行 --agent guide，阅读内置指南。
如果我没给路径，请使用 PATH 中的 ai-z。
用 --snapshot 采样一次，列出各 GPU 的使用率、已用显存、显存总量、
温度和功耗。将缺失的读数标为不可用。
请勿修改任何文件。
```

### 没有剪贴板时 {#without-a-clipboard}

在同一环境中运行以下命令，将输出的提示词复制给助手。从源码构建时，用 `./build/ai-z` 替换 `ai-z`。

```sh
ai-z --agent prompt
```

如果当前版本缺少 `--agent`，请参阅[从源码构建](installation.md#build-from-source)。Linux 上支持 `wl-copy`、`xclip`、`xsel` 或接受 OSC 52 剪贴板请求的终端。

## 排查训练减速 {#diagnose-a-training-slowdown}

在速度下降时提问。循环采样会让 CPU 和磁盘采集器持续运行，以测量两次采样间的变化。

```text
用 --snapshot --snapshot-loop 1000 监控我的训练任务。
30 秒后停止采样。
GPU 使用率下降时，CPU 负载、磁盘读取和显存用量如何变化？
列出支持瓶颈判断的读数。如果证据不足，
告诉我下一步该测什么。保留现有设置。
```

## 创建仪表盘 {#create-a-dashboard}

粘贴设置提示词后，先请助手起草一个布局。

```text
在当前文件夹的 training.json 中创建名为 Training 的仪表盘。
上方显示 CPU 历史，下方为每块 GPU 显示使用率条和显存条。
使用已安装的架构定义，用 AI-Z 验证文件。
不要改动已保存的视图和设置。
```

检查文件并用模拟读数预览布局。

```sh
ai-z --check-view training.json
ai-z --debug --view training.json
```

要保留结果，在 AI-Z 中依次按 **4** 和 **I**。粘贴文件路径并导入，按 **Enter** 选中。手写示例见[自定义视图](custom-views/index.md#make-a-dashboard)。

## 修改偏好设置 {#change-a-preference}

```text
将主题设为 Colorful，刷新间隔设为 1000 ms。
使用 AI-Z 的路径和默认值。保留所有无关设置，
包括重复的 viewOption 条目。向我展示修改内容。
```

允许外部编辑前，先关闭设置编辑器。重启 AI-Z 加载更改。按 **F4** 核对主题和采样间隔，或按 **V** 查看当前仪表盘的设置。

## 内置工具 {#built-in-tools}

| 命令 | 助手获取的内容 |
| --- | --- |
| `ai-z --agent guide` | 带实例的 Markdown 技能。若助手支持技能，将输出保存到其技能目录下的 `ai-z/SKILL.md`。 |
| `ai-z --agent paths` | 当前账户配置和视图路径的 JSON。 |
| `ai-z --agent defaults` | 该构建的默认设置。用户覆盖值保存在配置文件中。 |
| `ai-z --agent schema` | 支持的组件字段、布局规则和仪表盘指标 ID。 |
| `ai-z --check-view FILE` | 解析器验证结果。非零退出码表示出错。 |
| `ai-z --snapshot` | 可用设备指标的一份 [JSON 快照](cli.md#json-snapshots)。 |
| `ai-z --hardware` | 主机硬件报告。 |

分析趋势时，指定时限和指标。例如，每秒采集一次 GPU 功耗，共十次。快照字段名与仪表盘指标 ID 不同。创建视图时请使用已安装的架构定义。
