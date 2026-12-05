# syro

> **An infinite 2D canvas for Wayland.**  
> Pan in every direction, coast on trackpad momentum, zoom out to a bird's-eye overview, and arrange floating windows freely without workspaces or tiling grids.

## Highlights

- **Infinite 2D canvas** — Place windows anywhere in unbounded 2D space with smooth eased jumps and magnetic edge snapping.
- **Built for laptop trackpads** — Native 2-finger inertial scrolling, scroll latching across empty canvas, and zero idle CPU wakeups.
- **Zoom-out overview** — Fit every window into view (`Mod + Space`), click any window to zoom in and focus, or cancel with `Esc`.
- **Spatial recall** — 2D directional focus (`HJKL` / arrows) and spatial bookmarks (`1..9` + `0` home origin).
- **Runtime config & IPC** — Zero-dependency INI config (`~/.config/syro/syro.conf`) with live reload (`Mod + Shift + r` / `SIGHUP`) and the `syroctl` CLI.
- **Direct `neuwld` visuals** — Beveled window frames, mode-aware move/resize/pan cursors, and the optional `syro-bg` parallax dot-grid background companion.

## Build & Run

Requires `neuswc`, `neuwld`, `wayland-server`, `wayland-client`, `wayland-scanner`, `libinput`, and `xkbcommon`. Builds with both `meson` and `muon`.

```sh
meson setup build
meson compile -C build
meson test -C build
swc-launch ./build/syro
```

Optional parallax dot-grid background (run inside a `syro` session):

```sh
./build/syro-bg &
# or with subtle parallax depth:
./build/syro-bg --parallax 0.85 &
```

## Default Bindings

| Binding | Action |
| :--- | :--- |
| `Mod + Return` | Spawn terminal |
| `Mod + q` | Close focused window |
| `Mod + Space` / `Mod + o` | Toggle zoom-out overview (`Esc` cancels) |
| `Mod + =` / `-` / `BackSpace` | Zoom in / zoom out / reset zoom |
| `2-finger scroll` | Pan on empty canvas, scroll inside windows |
| `Mod + 2-finger scroll` | Pan canvas anywhere |
| `Mod + Tab` / `Shift + Tab` | Cycle windows (eased jump if off-screen) |
| `Mod + HJKL` / `Arrows` | 2D directional focus |
| `Mod + 1..9` / `Shift + 1..9` | Jump to / save spatial bookmark |
| `Mod + 0` | Ease back to home origin |
| `Mod + c` / `m` / `f` | Center / toggle maximize / toggle fullscreen |
| `Mod + Shift + HJKL` / `Arrows` | Snap focused window to viewport half |
| `Mod + Left-Drag` | Move window (live magnetic snapping) |
| `Mod + Right-Drag` / `Shift + Left-Drag` | Resize window |
| `Mod + Shift + r` | Reload `~/.config/syro/syro.conf` |
| `Mod + Shift + e` | Quit compositor |

## Configuration (`~/.config/syro/syro.conf`)

```ini
[general]
mod = logo
terminal = kitty

[decor]
border_width = 3
titlebar_height = 24
active_color = #6e9eff
inactive_color = #3a3f4b

[physics]
inertia = true
friction = 7.5
jump_duration_ms = 220

[bindings]
Mod+d = spawn kitty
```

## Control CLI (`syroctl`)

```sh
./build/syroctl query camera
./build/syroctl query windows
./build/syroctl pan 240 0
./build/syroctl overview toggle
./build/syroctl bookmark save 1
./build/syroctl reload
```
