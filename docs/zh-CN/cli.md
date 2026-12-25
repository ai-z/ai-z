# 命令行参考

不带参数运行 `ai-z` 可打开终端界面。按 **F1** 并排查看快捷键和 **Params**。终端宽度不足 80 列时，按 **Tab** 切换列表。用 **↑**、**↓**、**Page Up** 或 **Page Down** 滚动。

在命令行用 `ai-z --help` 查看已安装版本的参数，用 `ai-z --version` 查看版本号。

## 仪表盘命令 {#dashboard-commands}

| 命令 | 行为 |
| --- | --- |
| `ai-z --debug` | 模拟时间线、进程和推理。基准测试仍在本机实际运行。 |
| `ai-z --view FILE` | 打开 JSON 布局，保留已保存的选择。 |
| `ai-z --check-view FILE` | 验证布局并退出。输入无效时返回非零状态码。 |
| `ai-z --lang zh-CN` | 选择简体中文。英语用 `en`。 |
| `ai-z --agent prompt` | 打印[编程助手](assistants.md)的设置提示词。其他资源包括 `guide`、`paths`、`schema` 和 `defaults`。 |

在源码目录试用 GPU Fleet 预设。

```sh
ai-z --check-view examples/views/gpu-fleet.json
ai-z --debug --view examples/views/gpu-fleet.json
```

## JSON 快照 {#json-snapshots}

不打开仪表盘，直接将一次采样写入文件。

```sh
ai-z --snapshot > snapshot.json
```

JSON 对象包含 UTC 时间戳 `timestamp` 和 `devices` 数组。按 `device_type` 选择条目。读数包含单位字符串，缺少字段表示数据不可用。对 GPU 而言，`vram_util` 和旧字段 `mem_util` 表示显存占用率，`memory_activity` 表示内存控制器活动。

```python
import json
import subprocess

sample = json.loads(subprocess.check_output(["ai-z", "--snapshot"]))
for device in sample["devices"]:
    if device["device_type"] == "gpu":
        print(device["device_name"], device.get("gpu_util", "unavailable"))
```

用 `ai-z --snapshot --snapshot-loop 1000` 每秒刷新一次，按 **Ctrl+C** 停止。默认间隔 500 ms。此模式在采样间清屏。需要机器可读的日志时，请用单次快照或 [Python 采样器](python.md#log-a-short-run)。

## 报告 {#reports}

- `ai-z --hardware` 打印硬件报告并退出。
- `ai-z --bench-report` 运行[基准测试套件](benchmarks.md)并打印 HTML 保存路径。仅导出已有结果时，在 Benchmarks 页按 **2**。

## Windows 诊断 {#windows-diagnostics}

根据缺少的指标选择命令。便携版使用 `.\ai-z.exe`。

| 选项 | 诊断内容 |
| --- | --- |
| `--diag-pcie` | PCIe 链路详情 |
| `--diag-adlx` | AMD ADLX |
| `--diag-igcl`, `--diag-igcl-full` | Intel Graphics Control Library |
| `--diag-d3dkmt` | D3DKMT VRAM |
| `--diag-pdh-gpu` | Windows GPU 内存计数器 |

## 配置文件 {#configuration-files}

运行 `ai-z --agent paths` 查看当前配置和视图目录。Linux 默认使用 `~/.config/ai-z/`，若设置了 XDG 配置目录则使用 `$XDG_CONFIG_HOME/ai-z/`。设置保存在 `config.ini`，导入的布局在 `views/`。外部编辑后请重启 AI-Z。
