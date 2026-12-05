# World Generator

## Command-line options

Run `vulkan_engine` from the `bin` folder. It renders the `structure` by default with deferred lighting and ray-traced shadows.

| Option | Meaning |
|---|---|
| `--scene NAME` | `structure`, `sponza`, `cornell`, `shapes`, `grid`, `unique`, `lights`, `animated` |
| `--renderer KEY` | `deferred` (default), `rt` (ray tracing only) or `forward` |
| `--width W --height H` | Window size |

Example:

```
vulkan_engine --scene sponza
```
