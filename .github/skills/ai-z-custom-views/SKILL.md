---
name: ai-z-custom-views
description: Create, edit, or troubleshoot AI-Z dashboard JSON for the Custom monitoring view. Use this for layouts, widgets, existing metric IDs, and importing or sharing views.
---

# AI-Z custom views

Use the [view schema](../../../examples/views/view.schema.json) for widget fields and metric IDs. Start from the closest [preset](../../../examples/views/) and change only what the user needs.

1. Write a standalone JSON file with `"version": 1`, a `title`, and a `layout`. Use a `column` to stack widgets. Use a `row` for side-by-side widgets; `stackBelow` is the width in terminal columns below which they stack.
2. Use `timeline` for history, `bar` for percentages, `value` for a live reading, and `text` for a static label. Only use metric IDs allowed for that widget in the schema. `gpu.*` refers to the first adapter outside a `gpus` repeat. Use `cpu.core.*` only inside a `cpu.cores` repeat, and `gpu.index` only inside a `gpus` repeat. Do not nest repeats.
3. Run `ai-z --check-view dashboard.json` with the target executable (`./build/ai-z` in a checkout). This runs the dashboard parser without opening the UI. On a nonzero exit, fix the reported error and rerun the check.
4. To inspect the layout in a terminal, use `ai-z --debug --view dashboard.json` with simulated data. Omit `--debug` to check live readings and hardware support.
5. Open **Custom** (`4`) and press `I` to import. Press `Enter` to save and open the imported view. Use `V` to configure the displayed dashboard. To share it, give users the JSON file or a direct HTTPS link to the file.
