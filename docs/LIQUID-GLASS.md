# Glass settings and menus

Historical glass UI implementation notes. The subsequent settings redesign uses
an opaque sidebar/content layout; Dock and menu materials remain unchanged.
See `docs/REFINEMENT.md`, "Opaque sidebar settings", for the current validation.

The settings panel, Dock context menu, and window selection menu share a light
glass treatment inspired by macOS Liquid Glass. This is a native Windows
approximation using Direct2D drawing and DWM transient backdrops, not Apple's
refraction renderer.

- Preserve the top navigation and lower settings controls, all saved preferences,
  and English/Chinese localization.
- Preserve Win32 menu selection, keyboard navigation, Escape dismissal, and
  checkbox/trackbar behavior. Context menus remain HMENU menus, with owner-drawn
  rows, a thread-local creation hook, and a subclass removed at destruction.
- Use system-controlled background blur, rounded selections, thin highlights,
  translucent groups, blue switches, and custom slider painting.
- Follow the Windows transparency preference and composition availability;
  unsupported or disabled backdrops use solid backgrounds.
- Create the drawing resources when a panel or menu needs them, share them while
  open, and release them when the last panel/menu closes. No polling, desktop
  capture, web view, or continuously running UI animation is added.
- Use the system message font for both UI languages, and share body text formats
  to limit font fallback and glyph cache overhead.

## Validation on this computer

Release build and both CTest suites pass. `scripts/test-settings.ps1` passes 158
checks, including saved settings, all system shortcut combinations, English and
Chinese menus, active DWM backdrops, menu arrow keys/separator skipping, Escape,
color dialog cancellation, and ten panel open/close cycles. The script also
captures every page in both languages and both context menus.

The final full interaction run peaked at 37.55 MiB total working set and
11.92 MiB private working set. GDI objects stayed at 24 before/after ten reopens;
USER objects decreased from 16 to 15. Reports and screenshots are under
`out/reports/liquid-glass/`.

An additional normal runtime sample measured 26.87 MiB total working set before
opening settings and 44.12 MiB after settings interaction. The latter includes
Windows font/theme/composition caches retained after application resources are
released. These are samples on this machine, not a guaranteed process cap.
Mouse switch clicks and left/right slider keys were checked separately, with
their original settings restored afterward.

Real mixed-DPI monitor migration and Windows 10 backdrop fallback still need
verification on suitable displays/systems. DWM owns backdrop textures outside
the process; these process working-set numbers do not measure compositor/GPU
memory.

## Refinement update (2026-11-13)

See [REFINEMENT.md](REFINEMENT.md) for the current features and measurements.
The preceding numbers describe the 2026-10-31 implementation. Current menus paint once per WM_PAINT; controls submit only intersecting background groups. Sheen brushes are reused, transient text factories are isolated, and UI resources recover after D2D target loss. Solid, frosted, and clear modes persist across restarts; high contrast uses Windows system colors. Dock shelf modes remain software tint/alpha approximations and do not blur the desktop.
