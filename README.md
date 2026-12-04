# syro

Minimal infinite-canvas floating Wayland compositor written in C11 on top of `neuswc`.

- **Infinite 2D canvas** — 4-directional floating workspace with no rigid tags or tiling splits
- **Trackpad-first physics** — 2-finger panning with inertial coasting, eased jumps, and zero idle timer wakeups
- **Clean client pass-through** — unmodified 2-finger scroll pans on empty canvas and scrolls inside windows
- **Focused window controls** — server-side borders/titlebars, click-to-focus/raise, drag-to-move/resize

---

## Build & Test

Requires `swc` (`neuswc`), `wayland-server`, `libinput`, `xkbcommon`, and `meson` (also compatible with `muon`):

```sh
meson setup build
meson compile -C build
meson test -C build
```

Launch from a TTY via `swc-launch`:

```sh
swc-launch ./build/syro
```

---

## Controls

| Binding | Action |
| :--- | :--- |
| `Logo + Return` | Spawn terminal |
| `Logo + q` | Close focused window |
| `Logo + Shift + e` | Quit compositor |
| `Logo + Tab` / `Shift + Tab` | Cycle windows (eased jump if off-screen) |
| `Logo + 0` | Eased jump to canvas origin `(0, 0)` |
| `Logo + Ctrl + Arrows/HJKL` | Pan canvas |
| `Logo + Alt + Arrows` | Resize focused window |
| `Logo + 2-finger scroll` | Pan canvas anywhere |
| `2-finger scroll` | Pan on empty canvas, scroll in windows |
| `Left-click` | Focus, raise, or drag titlebar |
| `Logo + Left-Drag` | Move window |
| `Logo + Shift + Left-Drag` / `Right-Drag` | Resize window |
