# Bundled Dock icons

| Dock item | Collection | License |
| --- | --- | --- |
| Settings | [WhiteSur](whitesur/README.md) | [GPL-3.0](../../LICENSE) |
| Downloads folder | [WhiteSur](whitesur/README.md) | [GPL-3.0](../../LICENSE) |
| Show Desktop | [Fluent Emoji Flat / Microsoft, via Iconify](fluent-emoji-flat/README.md) | [MIT](fluent-emoji-flat/LICENSE.txt) |
| Recycle Bin | [WhiteSur](whitesur/README.md) | [GPL-3.0](../../LICENSE) |

Original SVGs, attribution, and licenses accompany the PNG resources. The PNGs
and full license texts are embedded in WinDock.exe. Windows WIC decodes them
once at load time, and the renderer caches only the display-sized bitmaps.
There is no SVG engine, web view, icon font, or online lookup at runtime.

Normal C++ builds use the checked-in PNGs and need neither Node.js nor network
access. To regenerate the transparent 256 x 256 PNGs after updating the local
SVGs, run from the project root:

```powershell
npm install --prefix .\out\icon-tools --no-save --package-lock=false --ignore-scripts --no-audit --no-fund @resvg/resvg-js@2.6.2
node .\scripts\prepare-icons.cjs
```

`windock.ico` is the application's own blue-and-white sidebar mark, reused for
the notification-area icon. It contains native 16, 20, 24, 32, 40, 48 and 64 px
images. Regenerate it with `node .\scripts\prepare-tray-icon.cjs`; the generator
uses only Node's built-in modules. Normal C++ builds use the checked-in ICO.
