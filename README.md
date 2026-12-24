# Drafter

A native Omarchy desktop writing app built with C++ and Qt Quick / QML. Write plain Markdown, track every version with git, stream inline edits from the AI CLIs already installed on your machine, and publish straight to [folderblog](https://github.com/ninepointlabs/folderblog).

Website: <https://drafter.ninepointlabs.com>

## Features

- **Plain Markdown editor** with an optional toggleable **folderblog metadata** drawer (`title`, `date`, `updated`, `tags`, `summary`, `image`, `slug`, `url`, `layout`, `weight`, `draft`). Empty fields are omitted and unknown custom keys are preserved.
- **Git-backed versioning** in `~/Writing/`. Every save commits atomically via `QSaveFile`. Inspect history, view unified diffs against your working copy, and restore any prior commit in one click.
- **Live inline AI editing** — streams revisions directly into the editor buffer, snapshots the previous version in git first, and presents a **Keep / Revert** review banner when complete.
- **Automatic AI CLI detection** — detects installed CLIs in `PATH` (`claude`, `agy`, `muse`, `grok`, `gemini`, `codex`, `opencode`, `llm`), plus optional direct Gemini and Anthropic API keys and custom entries via `custom_clis` in `~/.config/drafter/config.json`.
- **folderblog publishing** — lists blogs in `~/Blogs/`, remembers each draft's target blog/kind/slug link in `~/Writing/.drafter-links.json`, publishes atomically as draft or live, and runs `folderblog check` asynchronously.
- **Omarchy native** — follows the active Omarchy theme (light/dark, accent, rounding) and language live.

## Install

**With [autonomix-cli](https://github.com/ninepointlabs/autonomix-cli)**:

```sh
autonomix-cli add https://github.com/ninepointlabs/drafter
```

**Build from source** (requires `cmake`, `make`, a C++17 compiler, `git`, and Qt 6 `base`, `declarative`, `svg`, `wayland`):

```sh
git clone https://github.com/ninepointlabs/drafter.git
cd drafter
./bin/build
cmake --install build --prefix ~/.local
```

## Shortcuts

| Key | Action |
| --- | --- |
| `Ctrl+N` | New draft |
| `Ctrl+S` | Save & commit version |
| `Ctrl+K` | Focus AI prompt bar |
| `Ctrl+M` | Toggle metadata drawer |
| `Ctrl+H` | Toggle version history drawer |
| `Ctrl+P` | Publish to folderblog |
| `Ctrl+,` | Optional AI API keys |
| `F1` / `Ctrl+?` | Shortcuts overlay |
| `Ctrl+Q` | Quit |

## Custom AI CLIs

Drafter checks `PATH` automatically for `claude`, `agy`, `muse`, `grok`, `gemini`, `codex`, `opencode`, and `llm`. To add any other CLI, edit `~/.config/drafter/config.json`:

```json
{
  "custom_clis": [
    {
      "id": "mycli",
      "executable": "mycli",
      "args": ["--prompt", "{prompt}"]
    }
  ]
}
```

If `{prompt}` is omitted from `args`, the prompt is piped on stdin.

## Development

```sh
./bin/build
./bin/test -V
```

## License

MIT — see [LICENSE](LICENSE).
