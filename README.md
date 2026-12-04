# syro

> **An infinite 2D canvas for Wayland.**  
> Pan in every direction, coast on trackpad momentum, and arrange windows freely without workspaces or tiling grids.

- **Space instead of workspaces** — Drop windows anywhere on an unbounded 2D plane and glide between them effortlessly.
- **Built for laptop trackpads** — Native 2-finger inertial scrolling, eased camera jumps, and zero idle CPU wakeups.
- **Minimal C11 core** — Fast, lightweight, and dependency-lean on top of `neuswc`.

## Quick Start

```sh
meson setup build
meson compile -C build
swc-launch ./build/syro
```

## Basics

- **`Logo + Return`** — Open terminal
- **`2-finger scroll`** *(or `Logo + scroll`)* — Pan the canvas with momentum
- **`Logo + Tab`** / **`Logo + 0`** — Ease to another window or back to origin
- **`Logo + Left/Right-Drag`** — Move or resize any window
- **`Logo + Shift + e`** — Quit
