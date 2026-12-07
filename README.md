# vita-batdisplay

A hardened, bug-fixed fork of [`nowrep/vita-shellbat`](https://github.com/nowrep/vita-shellbat) — a taiHEN plugin for PS Vita that displays the battery percentage in the `SceShell` status bar.

![Screenshot](doc/screenshot.jpg)

The built binary remains `shellbat.suprx` so it can be used as a **drop-in replacement** for the original plugin.

## What this fork fixes

Compared to upstream `nowrep/vita-shellbat` (`v1.2`), this fork (`v1.3`) fixes several memory safety, concurrency, and stability issues inside `SceShell`:

- **Eliminates out-of-bounds buffer write (`a2` overflow):** Upstream appended `"  XX%"` directly past `a2[a2_size]` in the caller's buffer without knowing its capacity. This fork copies the UTF-16 string into a bounds-checked local buffer (`tmp[128]`) before calling `TAI_CONTINUE`.
- **Fixes multi-thread race condition in `SceShell`:** Upstream used a single global `in_draw_time` flag, allowing other threads calling `some_strdup` concurrently to have the battery percentage appended to unrelated strings. This fork scopes the hook to the active thread via `draw_tid == sceKernelGetThreadId()`.
- **Prevents out-of-bounds read on short strings:** Validates `a2_size >= 2` and explicitly checks for `AM`/`PM` before computing `ampm_start`, avoiding `a2[-1]` reads and false matches on arbitrary strings ending in `'M'`.
- **Avoids false `0%` and invalid font sizing:** Initializes `oldpercent = -1` and tracks `bat_appended`, so if `scePowerGetBatteryLifePercent()` fails or nothing was appended, the time string is left untouched and `scePafWidgetSetFontSize` is not called with stale indices.
- **Zero-stack fast path on `some_strdup`:** Splits battery formatting into a `noinline` cold path so unrelated `some_strdup` calls in `SceShell` execute a direct tail-call with zero stack allocation and no syscalls.
- **Safer hook lifecycle & cleanup:** Initializes `g_hooks` to `{-1, -1}`, checks return values for both `taiHookFunctionOffset` calls, rolls back hook 0 if hook 1 fails, and releases hooks cleanly on `module_stop`.
- **Modern toolchain & optional debug logging:** Fixes `_start` alias signature for modern GCC (`-Wall -Wextra -Werror`), disables logging and drops `SceIofilemgr_stub` / unused `libk` by default (`-DENABLE_LOGGING=OFF`), and hardens `log.c` (`vsnprintf` bounds clamping, error checks, and proper descriptor closing).

## Supported Firmwares

Same `SceShell` NIDs/offsets as upstream:

- **Retail:** 3.55, 3.60, 3.65, 3.67, 3.68
- **TestKit (PTEL):** 3.60, 3.65
- **DevKit (PDEL):** 3.60, 3.65

## Installation

1. Download `shellbat.suprx` from the [Releases](../../releases) page.
2. Copy it to `ur0:tai/shellbat.suprx` (or `ux0:tai/shellbat.suprx`).
3. Add it under `*main` in your `tai/config.txt`:

```text
*main
ur0:tai/shellbat.suprx
```

4. Reboot your PS Vita.

## Building

Requires [VitaSDK](https://vitasdk.org/) with `taihen` headers/stubs installed (or specify `-DTAIHEN_DIR=/path/to/taihen`):

```bash
mkdir build && cd build
cmake ..
make
```

Optional CMake flags:
- `-DENABLE_LOGGING=ON` — enable debug logging to `ux0:shellbat.log`
- `-DTAIHEN_DIR=/path/to/taihen` — point to a local `taihen` directory containing `include/taihen.h` and `lib/libtaihen_stub.a`

## Credits & License

Forked from [`nowrep/vita-shellbat`](https://github.com/nowrep/vita-shellbat) by David Rosca and its contributors. Licensed under the [MIT License](LICENSE.md).
