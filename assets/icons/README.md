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

[`nuvio.svg`](nuvio.svg) is the source for the Nuvio monogram and Dock mark.
`windock.ico` embeds the mark at 12 native sizes from 16 to 256 px for the
executable, installer, and notification area. After installing
the same renderer above, run `node .\scripts\prepare-tray-icon.cjs` to regenerate
the ICO. Normal C++ builds use the checked-in ICO.
