---
name: ai-z-custom-views
description: Create or edit AI-Z dashboard JSON for the Custom monitoring view.
---

# AI-Z custom views

Use the [view schema](../../../examples/views/view.schema.json) for widget fields and metric IDs. Start from the closest [preset](../../../examples/views/) and change only what the user needs.

1. Write a standalone JSON file with `"version": 1`, a `title`, and a `layout`. Use a `column` to stack widgets. Use a `row` for side-by-side widgets; `stackBelow` is the width in terminal columns below which they stack.
2. Use `timeline` for history, `bar` for percentages, `value` for a live reading, and `text` for a static label. Only use metric IDs allowed for that widget in the schema. `gpu.*` refers to the first adapter outside a `gpus` repeat. Use `cpu.core.*` only inside a `cpu.cores` repeat, and `gpu.index` only inside a `gpus` repeat. Do not nest repeats.
3. Validate against the schema if a validator is available. If AI-Z is installed, preview with `ai-z --debug --view dashboard.json`. Launching without `--debug` uses real telemetry; unsupported readings show as `N/A`.
4. Open **Config** (`F4`), tab to **Custom View**, and press `I` to import. To share it, give users the JSON file or a direct HTTPS link to the file, not a link to an HTML page.
