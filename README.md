# OpenUtilsMCP

**OpenUtilsMCP** is a lightweight, zero-dependency, public-domain MCP (Model Context Protocol) server written in C++17 using a custom POSIX HTTP/1.1 header (`tiny_http.hh`). Instead of forcing models to fight brittle custom string-quoting DSLs, it discovers executables in `~/.local/share/openutilsmcp/utils/`, advertises each valid utility as its own MCP tool, passes `arguments.args` directly to `argv`, and returns piped `stdout`/`stderr`.

> **License:** Public domain under **CC0-V1-Universal** (CC0 1.0 Universal). The entire project—server, `tiny_http.hh`, built-in utilities, installer, and protocol specification—is dedicated to the public domain.

---

## Why This Architecture Exists (and Why Alternate Implementations Work)

Most MCP integrations couple tool definitions tightly to one SDK or language runtime. OpenUtilsMCP flips that:

1. **Tool-per-utility MCP surface:** Any executable in `~/.local/share/openutilsmcp/utils/` that answers `-d` with a non-empty description (exit code `0`) becomes a first-class MCP tool with typed `args: string[]`.
2. **Zero shell-quoting fragility:** Arguments are passed as discrete `argv` elements via `fork`/`execv`, avoiding AI hallucinations around nested quotes and backslashes.
3. **Zero external HTTP dependencies:** Uses `tiny_http.hh` (POSIX sockets, `Content-Length` + chunked decoding, `SIGPIPE` ignored, single-pass CORS and Private Network Access headers) instead of `httplib.h`.
4. **Language-agnostic utilities:** Utilities do **not** have to be C++. Any executable (Rust, Go, Python, shell, compiled C++) is valid as long as it supports `-d` and reads CLI arguments.
5. **Swappable server implementations:** Because the wire contract is just JSON-RPC 2.0 over HTTP (`/mcp`) plus the `~/.local/share/openutilsmcp/utils/` `-d` convention, third parties can write alternative servers—and if a community build has bugs, users can fall back to the official `OpenUtilsMCP` binary without rewriting their utilities.

---

## Getting the Source

Clone the repository and enter the project directory:

```bash
git clone https://github.com/darkyboys/openutilsmcp
cd openutilsmcp

```

Alternatively, download a source archive from the repository releases/code menu on GitHub (`[https://github.com/darkyboys/openutilsmcp](https://github.com/darkyboys/openutilsmcp)`), extract it, and `cd` into the extracted folder.

---

## Quick Start (Linux)

### Recommended: Interactive CLI Installer

For most users and power users, `interactive-installer.cc` is the friendliest setup path (prompts for live command output, builds `openutilsmcp` with `-std=c++17 -O2 -Wall -pthread`, creates directories, optionally builds `utils/*.cc`, and installs to `/usr/local/bin`):

```bash
# Via Make
make interactive-install

# Or without Make
chmod +x install.sh
./install.sh

```

### Developer Build (`Makefile`)

```bash
make            # builds ./openutilsmcp (requires tiny_http.hh + -pthread)
make utils      # builds utilities in utils/
make install    # moves openutilsmcp to /usr/local/bin, creates dirs, moves built utils
make run        # builds and runs ./openutilsmcp
make clean      # removes build artifacts and interactive-install

```

### Uninstall

```bash
make uninstall
# or
chmod +x uninstall.sh
./uninstall.sh

```

Both remove `/usr/local/bin/openutilsmcp` and `~/.local/share/openutilsmcp/` (including any workspace files).

---

## Directory Layout & Runtime Paths

| Path | Purpose |
| --- | --- |
| `tiny_http.hh` | Custom C++17 POSIX HTTP/1.1 server header used by `main.cc`. |
| `~/.local/share/openutilsmcp/utils/` | Drop-in utility executables (auto-discovered on `tools/list` / `tools/call`). |
| `~/.local/share/openutilsmcp/workspace/` | Sandboxed workspace used by the optional built-in utilities. |
| `/usr/local/bin/openutilsmcp` | Installed server binary (created by `make install` or interactive installer). |

---

## Optional Built-in Utilities (`utils/`)

All built-in utilities are **optional** and **Linux-only**. You can skip them and bring your own tools.

| File | Built binary | Role |
| --- | --- | --- |
| `sandboxed_fs.hh` | *(header)* | Linux `openat2` (`RESOLVE_BENEATH`, `RESOLVE_NO_MAGICLINKS`) + `openat` fallback helpers. |
| `create.cc` | `create` | Creates sandboxed files or folders. |
| `read_file.cc` | `read_file` | Reads a file from the workspace using `sandboxed_fs.hh`. |
| `write_file.cc` | `write_file` | Writes/overwrites a file inside the workspace sandbox. |
| `list_workspace.cc` | `list_workspace` | Lists files/folders with relative paths and sizes. |
| `delete.cc` | `delete` | Removes a sandboxed file or folder (supports `-r` / `--recursive`). |
| `clean_workspace.cc` | `clean_workspace` | Clears workspace contents via `sandboxed_fs.hh` descriptor traversal (destructive). |

### Notes on Current Built-ins

* All built-in workspace utilities (`create.cc`, `read_file.cc`, `write_file.cc`, `list_workspace.cc`, `delete.cc`, and `clean_workspace.cc`) resolve the workspace via `HOME` / `getpwuid` and confine operations through `sandboxed_fs.hh` with `stderr` diagnostics.
* `make install` uses `-mv` with `2>/dev/null` when moving `utils/*` binaries; missing optional binaries are ignored, and third-party utilities are not guaranteed to honor the workspace sandbox.

---

## Writing Your Own Utility (Any Language)

1. Place an executable file in `~/.local/share/openutilsmcp/utils/join_args` (or any valid utility name).
2. Handle `-d` by printing a concise description to `stdout` and exiting `0`. (If `-d` fails or outputs nothing, `OpenUtilsMCP` ignores it.)
3. Read your inputs from `argv[1..]`, write results to `stdout`, and return a non-zero exit code on errors.

```bash
#!/usr/bin/env bash
if [ "$1" = "-d" ]; then
  echo "Joins arguments with a space"
  exit 0
fi
printf '%s\n' "$*"

```

---

## Implementing a Compatible Server (Spec Summary)

* **Endpoint:** `POST /mcp` (JSON-RPC 2.0), `OPTIONS` CORS preflight support for browser/WebUI clients.
* **Methods:** `initialize`, `notifications/*` (`202`), `ping`, `tools/list`, `tools/call`.
* **Discovery:** Scan `~/.local/share/openutilsmcp/utils/`, filter to safe executable names, probe `<bin> -d`.
* **Execution:** Map `params.name` to the binary and `params.arguments.args` to `argv[1..]`, capturing `stdout`/`stderr` via pipes.

---

## License

Released under **CC0-V1-Universal** (CC0 1.0 Universal). No attribution is required; copy, modify, distribute, and re-implement freely.
