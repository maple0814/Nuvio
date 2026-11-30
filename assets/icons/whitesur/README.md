# WhiteSur icons

Settings, Downloads folder, and Recycle Bin use the macOS Big Sur-style
[WhiteSur icon theme](https://github.com/vinceliuice/WhiteSur-icon-theme)
by vinceliuice and contributors, licensed under **GPL-3.0**. These are
open-source theme assets, rather than icons extracted from macOS.
The GPL version 3 text is in [LICENSE](../../../LICENSE) and embedded in WinDock.exe.

Source revision: `73d8040da51a9ed74e47c7366e7e9ff437601a5c`.
Retrieved: 2026-10-31.

| Dock item | Local source | Original source |
| --- | --- | --- |
| Settings | [settings.svg](settings.svg) | [preferences-system.svg](https://github.com/vinceliuice/WhiteSur-icon-theme/blob/73d8040da51a9ed74e47c7366e7e9ff437601a5c/src/apps/scalable/preferences-system.svg) |
| Downloads folder | [folder.svg](folder.svg) | [folder.svg](https://github.com/vinceliuice/WhiteSur-icon-theme/blob/73d8040da51a9ed74e47c7366e7e9ff437601a5c/src/places/scalable/folder.svg) |
| Recycle Bin | [recycle-bin.svg](recycle-bin.svg) | [user-trash.svg](https://github.com/vinceliuice/WhiteSur-icon-theme/blob/73d8040da51a9ed74e47c7366e7e9ff437601a5c/src/places/scalable/user-trash.svg) |

The original SVGs are included without modifications. The matching transparent
256 x 256 PNGs are rendered locally from those SVGs with `@resvg/resvg-js` 2.6.2.
See [the icon overview](../README.md) for generation instructions.

The non-empty Recycle Bin variant (`recycle-full.svg` / `.png`, 2026-11-13)
is a local derivative of `recycle-bin.svg`, adding vector paper shapes above
the opening. It retains the same GPL-3.0 license; it is not the upstream
`user-trash-full.svg`.
