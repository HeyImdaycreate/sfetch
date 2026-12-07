![GitHub release (latest by date)](https://img.shields.io/github/v/release/HeyImdaycreate/sfetch)

# sfetch

Suckless system info fetcher. One C file, zero dependencies, ~1.4 ms.

## Philosophy

Most system fetchers are bloated. They spawn shell processes, parse JSON, load heavy libraries, and take 20–300 milliseconds to print a few lines of text. 

`sfetch` does the opposite. It follows the [suckless](https://suckless.org/) philosophy:
- **Simplicity:** No `fork()`, no `popen()`, no external tools.
- **Speed:** Reads `/proc` and `/sys` via `mmap()`, parses with `memchr()`, and outputs the entire buffer with a single `write()`.
- **Control:** Configuration is done at compile time via `config.h`. No external config files to parse.

| | Startup | Dependencies | Binary size |
|---|---|---|---|
| **sfetch** | **~1.4 ms** | **none** | **~20 KB** |
| fastfetch | ~15–30 ms | libc++, JSON | ~1.5 MB |
| neofetch | ~150–300 ms | bash, jq | ~15 KB |

## Build

```sh
make
./sfetch
