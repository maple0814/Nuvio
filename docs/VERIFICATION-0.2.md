# 0.2 application-manager verification

Date: 2026-10-30. Results are measurements of this machine and sampled periods, not guarantees for every display, Shell extension, or application.

## Build and automated checks

- Release and Debug x64 builds pass with `/W4 /WX`.
- Layout model: 201,794 checks pass across 1-32 items.
- Application suite: 55 checks cover versioned Unicode pin settings, replacement and failure paths, path identities, packaged IDs, merge/group ordering, shortcut arguments, working directory, icon reuse, fixture launch, window visibility filters, minimization/restoration, notification, and close.
- The window fixture is an isolated child process created by the test itself; the test does not close, launch, or alter unrelated user applications.

## Resource measurements

MiB is 1,048,576 bytes. Private working set and total working set are separate columns.

| Scenario | Duration | Private WS sampled peak | Total WS sampled peak | Private commit sampled peak | Notes |
| --- | ---: | ---: | ---: | ---: | --- |
| 21 visible entries, live tracker, 100% | 60 s | 12.48 MiB | 41.65 MiB | 18.39 MiB | Normal pins, real HWND tracking, active/idle animation cycle |
| 21 visible entries, live tracker, 200% draw simulation | 12 s | 15.41 MiB | 49.17 MiB | 22.30 MiB | Simulated scale on one display; not mixed-DPI validation |
| Normal runtime, idle | 10 s | 11.34 MiB | 39.16 MiB | 16.84 MiB | No rendering during the observed interval; measured CPU time did not increase |
| Normal runtime, pointer exercise | 20 s | 11.42 MiB | 39.16 MiB | 16.84 MiB | Automated cursor motion; no item launch or click |
| Real drag, shortcut launch, activation, unpin, close | short interactive pass | — | about 43.8 MiB after fixture exit | about 14.5 MiB after fixture exit | Dock starts at about 36 MiB total WS; transient fixture process excluded from Dock's process measurement |

The original `IFileOpenDialog` added roughly 30 MiB to the resident Dock on this machine. Ordinary Shell execution of a `.lnk` pushed it to about 60 MiB. Both paths were removed from the common resident path: simple executable shortcuts use `CreateProcessW`, and adding an item uses drag-and-drop. Special shortcuts and Shell destinations may still load more components and have no hard memory cap.

The 30 MiB goal is plausible for the private working set in the tested configuration. It is not achieved for total resident working set. At the tested 200% simulation the total sampled peak was almost 50 MiB, leaving little headroom for arbitrary third-party Shell components. Windows shared modules, compositor/GPU resources, and transient file/Shell operations are not fully represented by a single task-manager number.

## Dock sections and built-in Settings item

Date: 2026-10-31. Release build and both CTest suites pass after adding two section boundaries. Layout tests cover one/two separators, duplicate indices, and an empty running section. Application tests cover pin migration and ordering.

- Fixed pins remain in their saved order on the left, including user folders such as Downloads.
- Unpinned apps with eligible windows occupy the middle section. A pinned app stays in the fixed section and is not duplicated.
- The built-in Settings item launches through its Windows AppsFolder identity and uses the system Settings executable for its icon.
- Recycle Bin is unique, cannot be removed from the Dock, and is always placed in the rightmost section.
- Existing `pins.ini` entries were preserved; Settings was appended and Recycle Bin moved to the end. The migrated list contains 9 items.
- Live desktop capture: `out/reports/dock-three-zones.png`.

## Real interaction validation

- Dragged an isolated `.lnk` onto the Dock and verified it was persisted in `%LOCALAPPDATA%\WinDock\pins.ini`.
- Clicked the real Dock icon to launch a fixture with shortcut arguments and working directory; confirmed both.
- Closed one fixture window, minimized the other, and clicked the Dock item to restore and foreground it.
- Used the Dock's native context menu to remove the pin; the running fixture remained visible as a temporary item until it exited.
- Confirmed the shortcut file and fixture marker were removed by the test. No unrelated window or file was changed.
- `%LOCALAPPDATA%\WinDock\prototype.ini` retains the pre-existing medium-icon and auto-hide-off preferences.

Supporting records: `out/reports/v02-tracking-20-60s.json`, `out/reports/v02-tracking-20-2x.json`, `out/reports/v02-normal-interaction.json`, `out/reports/v02-normal-idle.json`, `out/reports/v02-ui-memory-stages.json`, `out/reports/v02-ui-integration.txt`, and `out/reports/dock-v02-final.png`.

## Appearance settings update

Date: 2026-10-31. Added persistent size, panel opacity, corner radius, and background color choices. The panel alpha and gradient brush are updated in place; no settings window or UI framework stays resident.

| Scenario | Duration | Private WS sampled peak | Total WS sampled peak | Private commit sampled peak | Notes |
| --- | ---: | ---: | ---: | ---: | --- |
| Release smoke test, 20 icons, 100% | 12 s | 10.71 MiB | 39.25 MiB | 16.67 MiB | Animated and idle phases; idle rendering stopped |

The selected custom background color uses the built-in Windows color chooser on demand. This smoke test covers renderer initialization and animation paths, not interactive traversal of each menu option.

## Settings panel and localization verification

Date: 2026-10-31. `scripts/test-settings.ps1` exercised the five-page settings panel in English and Chinese, default-language loading, immediate language switching and persistence, localized Dock context-menu entries in both languages, color presets, color-dialog cancel, checkbox persistence, slider preview/save behavior, reset, ten open/close cycles, and screenshots for both languages.

- 59 assertions passed at 96 DPI.
- Release test peak: 41.37 MiB total working set and 12.43 MiB private working set, including the native color chooser, Chinese page rendering, and both localized context menus.
- GDI objects stayed at `56 -> 56`; USER objects stayed at `15 -> 15` after ten reopen cycles.
- Screenshots: `settings-page-0.png` through `settings-page-4.png` and `settings-page-zh-0.png` through `settings-page-zh-4.png` under `out/reports/`.
- The panel creates controls only for its active page; changing pages destroys the previous page's controls, and closing the panel releases its fonts and background brush. `comdlg32.dll` is present only while the system color chooser is open. Common Controls v6 is declared in the application manifest.

## Limits still to resolve

- On some profile folders, same-directory file rename reports `ERROR_NOT_SAME_DEVICE`; the save path keeps a `.bak` copy and uses a documented, non-atomic fallback. Do not manually edit `pins.ini` while WinDock runs.
- App identity is an explicit AppUserModelID when reliable, otherwise the complete executable path. Argument-specific windows and some browser/terminal/store apps still need explicit shortcut identity or special treatment.
- Foreground activation is governed by Windows; focus stealing is not forcibly bypassed.
- Tool, owned, invisible, cloaked, empty-title, self, shell and no-activate windows are filtered. Protected processes without readable identity may not appear.
- Only the default display/work-area behavior has been exercised. Mixed-DPI monitors, full-screen exclusion, Explorer restart, sleep/wake and long soak are future checks.
- Rendering remains a translucent gradient, not real macOS background blur; no Apple-only assets are bundled.
