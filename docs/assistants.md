# Coding assistants

Use Claude Code, Codex, GitHub Copilot or another coding assistant to inspect telemetry, create a dashboard or edit preferences. Give the assistant terminal access on the machine running AI-Z.

## Connect your assistant

1. Start AI-Z on the machine you want to monitor. Press **F4** to open **Config**.
2. Press **P** or click **Copy AI prompt** in the coding assistant box. It appears to the left of the settings, or below them in narrow terminals.
3. Paste the prompt into your assistant's chat. Add one of the example prompts or describe your own task, then send the message. Review any requests to run commands.

[![Config with the Copy AI prompt button and five example prompts on the left and app settings on the right](../screenshots/config.png)](../screenshots/config.png)

The copied prompt identifies your executable and tells the assistant to run `--agent guide`. Copying it leaves your settings and telemetry out of the clipboard. The assistant can read local data when you allow it to run commands. Check what you share, particularly on a remote host.

## Try a read-only request

Append this request to the setup prompt. If `ai-z` is already on your assistant's PATH, you can also paste this example on its own.

```text
Read the built-in guide with --agent guide using my AI-Z executable
(ai-z on PATH if I didn't supply a path). Take one snapshot with
--snapshot. List each GPU, its utilization, VRAM used and total,
temperature and power. Mark missing readings as unavailable.
Do not change any files.
```

### Without a clipboard

Run this in the same environment and copy the printed prompt into your assistant. If you built from source, use `./build/ai-z` instead of `ai-z`.

```sh
ai-z --agent prompt
```

If your build lacks `--agent`, follow [Build from source](installation.md#build-from-source). On Linux the app can use `wl-copy`, `xclip`, `xsel` or a terminal that accepts OSC 52 clipboard requests.

## Diagnose a training slowdown

Ask while the slowdown is happening. The snapshot loop keeps the CPU and disk collectors running between samples so they can measure changes.

```text
Monitor my training run with --snapshot --snapshot-loop 1000.
Stop sampling after 30 seconds.
When GPU usage drops, what happens to CPU load, disk reads and VRAM?
Show the readings that support a likely bottleneck. If the evidence
is inconclusive, tell me what to measure next. Leave settings unchanged.
```

## Create a dashboard

After pasting the setup prompt, ask for a draft first.

```text
Create a dashboard called Training in training.json in this folder.
Put CPU history above a utilization bar and a VRAM bar for each GPU.
Use the installed schema and validate the file with AI-Z.
Leave my saved views and settings untouched.
```

Check the file and preview the layout with simulated readings.

```sh
ai-z --check-view training.json
ai-z --debug --view training.json
```

To keep the result, press **4** and then **I** in AI-Z. Paste the file path, import it and press **Enter** to select it. See [Custom views](custom-views/index.md#make-a-dashboard) for a hand-written example.

## Change a preference

```text
Set the color theme to Colorful and the refresh interval to 1000 ms.
Use AI-Z's paths and defaults. Preserve all unrelated settings,
including repeated viewOption entries. Show me the changes.
```

Close an open settings editor before allowing external edits. Restart AI-Z to read changes. Open **F4** to verify the theme and sampling interval, or **V** to inspect a dashboard's own settings.

## Built-in tools

| Command | What the assistant gets |
| --- | --- |
| `ai-z --agent guide` | A portable skill in Markdown with a worked example. For assistants that support skills, save the output as `ai-z/SKILL.md` under their skills directory. |
| `ai-z --agent paths` | JSON with this account's configuration and views paths. |
| `ai-z --agent defaults` | The build's default settings. Your saved overrides live in the config file. |
| `ai-z --agent schema` | Accepted widget fields, layout rules and dashboard metric IDs. |
| `ai-z --check-view FILE` | Parser validation. A nonzero exit status signals an error. |
| `ai-z --snapshot` | One [JSON snapshot](cli.md#json-snapshots) of available device telemetry. |
| `ai-z --hardware` | A hardware report for the host. |

For trends, specify a time limit and the readings you want. For example, ask for ten GPU power samples one second apart. Snapshot field names differ from dashboard metric IDs. Use the installed schema when creating a view.
