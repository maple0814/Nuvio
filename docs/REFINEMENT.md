# WinDock refinement - 2026-11-13

This revision prioritizes macOS-like interaction and process memory. The main
budget is **total process working set**, with a preferred idle target of 30 MiB
and a normal interaction target below 50 MiB. Private working set and private
commit are supplementary measurements. No working-set trimming is used.

## Implemented

- Dock and menus share persisted Solid / Frosted / Clear choices. Solid is
  opaque; Clear reduces tint. Menus use the supported DWM backdrop; the Dock
  remains a software alpha/gradient approximation without desktop blur or
  optical refraction. Settings now use a separate opaque sidebar/content
  palette, with no DWM backdrop or sheen, independent of those choices.
- Menus paint once per WM_PAINT. Native owner drawing still handles selection
  changes. Controls draw only intersecting background groups, and sheen brushes
  are reused. Transient UI text uses isolated DirectWrite factories; Dock label
  text resources release when the pointer leaves.
- Ordinary pins can be dragged to reorder or dragged away to unpin. Save occurs
  at drop, cancellation restores the original order, and Escape/capture loss
  cannot turn the following mouse-up into an application launch. System items
  and Recycle Bin are protected. Unpinning never deletes a file or closes an app.
- Layout changes interpolate existing item bounds and the shelf; new icons grow
  into their space. The animation timer stops after settling, and Windows'
  reduced-animation preference still applies.
- Behavior settings provide a folder path, display selection, and fullscreen
  avoidance. A custom folder remains selected after hiding/re-enabling its icon.
  Paths accept surrounding quotes and environment variables. Invalid paths show
  an inline localized message and preserve the previous configuration.
- Recycle Bin listens for Shell changes, uses empty/non-empty icons, and offers
  Open and Empty actions. Empty uses Windows' confirmation UI; automated tests
  do not empty the user's Recycle Bin.
- Icons decode on one background COM thread, with a bounded queue replaced by
  the latest generation. The UI uploads only current results. A placeholder
  remains usable while loading; all decoded images are bounded to 256 x 256.
  The worker releases WIC/COM interfaces and its apartment between batches.
- Monitor selection persists by device identity, falls back to primary while a
  selected display is missing, and re-reads DPI after migration. Display/work
  area changes, resume, and Explorer restart trigger reconfiguration. Fullscreen
  avoidance observes foreground/window events rather than polling.
- High contrast uses Windows system colors and an opaque background. D2D target
  loss releases dependent resources so subsequent painting can recreate them.

## Verification

Release builds with `/W4 /WX`; both CTest suites pass. Application tests cover
user-pin reordering boundaries, system-item protection, custom-folder placement,
configuration round trips, and re-enabling a hidden custom folder.

`scripts/test-settings.ps1` passes **170 checks**, covering six pages in both
languages, three material modes, persistence, monitor/fullscreen settings,
taskbar recovery, menu keyboard behavior, and ten panel reopen cycles. Samples
allow native asynchronous window destruction to settle before comparing GDI and
USER counts. The test preserves the original configuration.

`scripts/test-interactions.ps1` passes **16 checks** using native window messages:
reorder persistence, cancellation, drag-out removal, protected pins, quoted
folder paths, path retention, and invalid-path handling without a blocking
dialog. It backs up the profile on disk before using a temporary test layout.
These are message-driven tests, not a claim that physical mouse interaction has
been exhaustively tested.

The fullscreen fixture was created, but Windows denied foreground activation.
The report explicitly marks fullscreen behavior as **not exercised**. Real
fullscreen games, mixed-DPI display migration, hot-plug, resume, Explorer restart,
high-contrast themes, and forced graphics-device loss need targeted system tests.

Reports and page/menu captures are under `out/reports/refinement/`:

| Report | Purpose |
| --- | --- |
| `settings-final.json` | Complete settings test in a fresh instance |
| `settings-retained-runtime.json` | Complete settings test in an already-running instance |
| `interactions.json` | Dragging, folder paths, and fullscreen test limitation |
| `normal-fresh-final.json` | Normal runtime before opening settings |
| `normal-after-settings-60s-final.json` | Final one-minute runtime after settings interaction |
| `smoke20-scale1-final.json` | Twenty icons at 100% drawing scale |
| `smoke20-scale2-tracking-final.json` | 200% drawing scale with real window tracking |

Final values appear in the table below. Sampling peaks
do not capture every transient allocation. DWM/GPU memory is outside the process
working-set figures, and simulated 200% scale does not validate mixed-DPI hardware.

## Longer tests

The smoke benchmark and live sampler accept up to 28,800 seconds. For example:

```powershell
.\scripts\smoke-test.ps1 -Seconds 3600 -Report .\out\reports\one-hour-animation.json
.\scripts\smoke-test.ps1 -Seconds 28800 -Report .\out\reports\eight-hour-animation.json
.\scripts\measure-live.ps1 -Seconds 28800 -Report .\out\reports\eight-hour-idle.json
```

One-hour and eight-hour tests have **not** been completed in this session. The
idle sampler and animation stress test answer different questions and should be
reported separately. A separate settings process remains an architectural option
if later measurements require it; it has not been introduced in this revision.

Third-party Shell extensions can retain memory or block their own decode call,
and a blocked extension can delay clean worker shutdown. UWP/PWA identities,
system-tray replacement, full accessibility APIs, and publishing remain separate
work items.

## Final measurements

All figures below are sampled on this computer, in MiB.

| Scenario | Total working set peak | Private working set peak | CPU, one core |
| --- | ---: | ---: | ---: |
| Normal fresh runtime | 30.25 | 6.22 | 0% |
| Settings, fresh instance | 41.73 | 12.56 | not measured |
| Settings, retained instance | 42.13 | 12.96 | not measured |
| After settings, 60 seconds | 40.84 | 12.39 | 0.026% |
| 20 icons, scale 1 | 31.93 | 10.04 | 0% |
| 22 icons with tracking, scale 2 | 47.21 | 15.85 | 0% |

After settings closed, the final 60-second run went from 40.84 to 40.20 MiB total working set. GDI stayed 24 -> 24; USER stayed 19 -> 17. The earlier three-minute run used the preceding event-filter revision; its stable resource counts helped locate unnecessary application rescans and must not be presented as a three-minute test of the final binary.

The preferred 30 MiB target is **not yet met** across normal UI use. These runs stayed under 50 MiB, but third-party Shell handlers, more applications, different DPI settings, and DWM resources remain outside any hard cap guarantee.

## Opaque sidebar settings

The settings window now uses an 840 x 620 DIP sidebar/content layout. The sidebar
groups Dock, Appearance, Background and Behavior above Language and About.
Content uses opaque light surfaces, thin group borders, aligned switches, and
flat buttons; there is no settings backdrop, translucency, gradient or sheen.
Navigation symbols are drawn as small vectors, with no additional icon/font
library. The folder input retains the native edit control with an opaque rounded
frame and a focus indicator.

`ApplyBackdrop(window, false)` disables DWM glass only for settings. Dock and
context menu material, opacity, color and corner radius remain independently
controlled by the existing preferences. Opening settings does not change them.
Settings still create only the current page and release transient drawing
resources on close. No new runtime dependency or redraw timer was added.

The Release build and both CTest suites pass. The updated settings script passes
**1192 checks** at 96 DPI, including sidebar geometry, non-overlapping content
in six pages and both languages, unchanged Dock preferences on open, exact solid
background samples in all three material modes, persistence and ten reopens.
GDI objects remain 24 -> 24 and USER objects 18 -> 18. Full settings interaction
peaked at **41.48 MiB total working set**, with **12.29 MiB private working set**.
Reports and captured pages are in `out/reports/solid-sidebar/`.

The native interaction script also passes its 16 checks, including folder-path
entry and retention after hide/show. Its fullscreen activation fixture was
denied foreground activation by Windows, so that scenario remains unverified.
A fresh normal instance sampled for five seconds peaked at **30.38 MiB total
working set**, with 0% sampled idle CPU. This is a short baseline, not a sustained
memory-cap guarantee. The preferred 30 MiB budget is still not met in settings.

## Running apps to pins and pinned-item management

Running applications can now be dragged from the middle section into the fixed
section. A blue insertion marker and localized "Keep in Dock" hint indicate the
drop destination. New entries are inserted after protected system shortcuts and
before Recycle Bin, preserving their launch identity. The drop commits once on
release; cancellation, Escape, dropping outside, or returning to the running
section leaves pins unchanged. Capacity and duplicate checks preserve existing
pins. An empty user-pin section also accepts the first dragged application,
including when every optional system shortcut is hidden.

The new Pinned apps page lists all current pins in Dock order using a native
owner-drawn scrolling list, with a name and target or system-item description.
Move up, Move down and Unpin save immediately and update the Dock. System items
and Recycle Bin cannot be removed or reordered here; the Dock page still controls
optional system shortcuts. Unpinning an application leaves its windows and files
intact, so a running application returns to the middle section. Changes through
dragging, context menus and settings synchronize into an open list, retaining
selection when possible. Drawing uses the existing transient resources, with no
additional icon library, polling timer or runtime dependency.

Release builds and both CTest suites pass, including new insertion-boundary,
capacity, protected-item, duplicate and launch-metadata checks. The native
interaction script passes **43 checks** with a dedicated visible test window:
running-to-pinned insertion, invalid drops, cancel/Escape, returning to the middle,
restart persistence, live list synchronization, moving and unpinning, system
protection, first user pin and no-system-shortcut cases. The separate fullscreen
fixture still could not acquire foreground activation; that scenario remains
unverified. The test restores the original settings and pins after clean exit.

The settings script passes **1317 checks** across seven pages in both languages.
Total process working set peaked at **42.66 MiB** during complete settings
interaction, with **13.11 MiB** private working set; GDI stays 24 -> 24 and USER
18 -> 18 across ten reopens. A 20-icon, scale-1 smoke run peaked at **31.81 MiB**
total working set, stopped idle rendering and sampled 0% idle CPU. A five-second
fresh normal-runtime sample peaked at **31.07 MiB** total working set with 0%
sampled CPU. These short measurements do not establish a hard memory cap or meet
the preferred 30 MiB target. Reports and screenshots are under
`out/reports/pinned-apps/`.

## Follow-up: remove the built-in Downloads shortcut

File Explorer remains in the default pins. The separate Downloads entry, its
Dock visibility toggle and the Behavior folder-path controls have been removed.
Behavior now places display selection and fullscreen hiding in the first card;
the opaque settings layout and other Dock preferences are unchanged. Both help
languages describe the remaining Settings and Show Desktop system shortcuts.

Existing version-1 pin files are migrated once, recording
`FolderShortcutMigrated=1`. The old Downloads pin is removed, File Explorer and
other pins retain their metadata and order, and old custom folder actions become
ordinary editable pins. Obsolete `ShowDownloadsItem` and `FolderPath` settings
are deleted after the pins are saved successfully. A folder explicitly pinned
after migration, including Downloads, survives subsequent restarts as a user
pin. No folder contents are modified.

Release and both CTest suites pass. The interaction script passes **55 checks**,
including migration, restart persistence, custom-folder management and existing
running-app drag and pinned-manager behavior. The fullscreen activation case
still cannot be exercised when Windows denies foreground activation. The
settings script passes **1157 checks**, with all seven pages in both languages;
the affected Dock, Behavior and Pinned apps screenshots were inspected. GDI
stays 24 -> 24 and USER 18 -> 18 across ten reopens. Total working set peaked at
**41.84 MiB** during settings interaction.

The actual user profile was also restarted and verified: Settings, Show Desktop,
File Explorer, Microsoft Edge and Recycle Bin remain; only Downloads was removed,
with other saved preferences unchanged. A five-second normal-runtime sample
peaked at **30.88 MiB** total working set (**6.68 MiB** private working set), with
0% sampled CPU. This short sample remains above the preferred 30 MiB target and
does not establish a hard cap. Reports and screenshots are under
`out/reports/remove-downloads/`.

## Follow-up: optional WinDock notification-area icon

Settings > Behavior now includes Show tray icon, enabled by default when
`[Dock] ShowTrayIcon` is absent. Changing the switch immediately registers or
removes WinDock's own Shell notification icon and saves the preference. Mouse
or keyboard activation opens Settings; the context menu reuses the existing
localized menu, including Settings, Help and Quit. Disabling the icon leaves
Dock operations available. Windows controls whether the icon appears directly
on the taskbar or in its hidden-icons area.

The icon reuses the existing blue-and-white sidebar mark, embedded as a native
multi-resolution ICO. No additional UI runtime, polling loop or idle timer is
introduced. The icon has a stable GUID, uses version-4 Shell callbacks with a
legacy fallback, restores on TaskbarCreated, and is removed on normal shutdown.
Repeated Shell-created notifications do not duplicate it. Owned icon handles
are released on hiding, failed registration and shutdown. Startup registration
failure does not prevent Dock operation; failed user activation restores the
previous switch state and displays an inline localized message.

Release and both CTest suites pass. The tray integration script passes **106
checks**, querying actual Shell registration for add/delete, repeated switches,
normal exit and tray-menu exit. Mouse/keyboard callback dispatch, English and
Chinese labels, enabled/disabled/missing startup preferences and stale callback
handling are covered. Recovery is tested by removing the test icon and sending
TaskbarCreated, including repeated notifications and a disabled preference;
Explorer itself was not restarted. After ten off/on cycles, GDI stays 25 -> 25
and USER 41 -> 41 once queued UI painting has settled.

The settings script passes **1206 checks**; both Behavior screenshots and the
native icon preview were inspected. Settings interaction peaked at **41.82
MiB** total working set; ten panel reopens keep GDI at 27 -> 27 and USER at
19 -> 19. The existing interaction script passes **56 checks**, including this
run's successfully activated borderless fullscreen fixture and preserved
Downloads migration / File Explorer behavior.

A five-second normal-runtime sample with the tray icon registered peaked at
**30.66 MiB** total working set (**6.46 MiB** private working set), with 0%
sampled CPU. The 20-icon, scale-1 smoke run peaked at **33.05 MiB** total working
set; idle rendering stopped, while its short idle CPU sample was 3.588% of one
core. These short measurements do not establish a memory cap or meet the
preferred 30 MiB total-working-set target. The real user's settings and pin files
were verified byte-for-byte against the pre-change backup, and the new normal
instance is running with its tray icon registered. Reports and screenshots are
under `out/reports/tray-icon/`.

## Follow-up: compact dark tray context menu

WinDock's notification-area menu now follows the supplied compact charcoal
reference: an opaque #252525 surface, thin inset dividers, 28-DIP text rows,
restrained gray selection and a dark native frame with small system corners.
The tray variant omits the branded heading and replay-animation command and
keeps the six existing global actions. No shortcut labels are invented.
Auto-hide has a visible checkmark; native HMENU keyboard navigation, Escape,
outside dismissal and command dispatch are preserved. High-contrast colors
follow the system palette; an actual high-contrast desktop was not tested.

The Dock and window-selection menus retain their existing glass presentation,
and the settings window retains its opaque sidebar layout. Both menu variants
share transient native drawing resources without adding polling or timers.
The nonclient popup frame is also painted dark, avoiding the default bright
border visible in the first rendering check.

Release and both CTest suites pass. The expanded tray script passes **219
checks**, covering English/Chinese output, selection pixels, row size and width,
check state, command execution, all three Dock materials, Escape, Quit and the
existing real Shell icon lifecycle checks. Across ten menu open/close cycles,
GDI stays 21 -> 21 and USER 20 -> 20. Tray/settings interaction sampled a peak
total working set of **39.88 MiB**. The settings regression passes **1206
checks**, with **41.81 MiB** peak total working set, GDI 27 -> 27 and USER
19 -> 19 across panel reopens. Actual English/Chinese tray captures, selected
and checked states, the Dock glass menu and a live desktop capture were
visually inspected.

A five-second normal-runtime sample peaks at **30.98 MiB** total working set
(**6.68 MiB** private working set), with 0% sampled CPU. This short sample is
still above the preferred 30-MiB target and does not establish a hard cap.
The real profile and pin files retain their pre-change SHA-256 hashes. The
new normal instance is running with its real tray icon registered. Reports
and captures are under `out/reports/tray-menu/`.

## Follow-up: independent Dock border opacity

Settings > Appearance now includes Border opacity / 边框不透明度, a native
0-100% slider with a live percentage value and localized guidance. Zero hides
both outline layers; 100% fully shows the highlight. The default 76% preserves
the previous highlight alpha and companion edge strength. Only the Dock's two
outline strokes change; shelf opacity, icons, separators, shadows, labels and
menu materials are independent. High-contrast rendering keeps a visible
system-colored outline without replacing the saved user preference.

`[Dock] BorderOpacity` is saved with the existing appearance preferences.
Dragging previews immediately and saves on release or focus loss, following
the existing slider behavior. Missing values default to 76; loaded values
are clamped to 0-100. Reset appearance restores 76. The Appearance page adds
one card in the existing sidebar layout, and English/Chinese help explains
the control. No new cache, timer, polling loop or UI runtime is introduced.

Release and both CTest suites pass. The expanded settings regression passes
**1420 checks**, including both languages, layout, preview-before-save,
release persistence, page changes, reset and independent shelf opacity.
The dedicated border script passes **34 checks**, covering missing/zero/full/
negative/over-limit startup values, normal restart and reset. Direct captures
of the layered Dock surface verify 0% versus 100% for all three materials;
changed pixels stay within the rounded outline, with zero changed interior
pixels. These captures avoid moving desktop content affecting the comparison.
Both localized Appearance pages and the edge captures were visually inspected.
The existing tray suite still passes **219 checks**.

The first settings run sampled **54.50 MiB** total working set. A same-session
comparison using the pre-change source backup measured **36.57 MiB** for the
old settings window and **37.02 MiB** for the new one. A full settings recheck
peaked at **42.18 MiB**, with GDI 27 -> 27 and USER 19 -> 19 across ten reopens.
The initial higher sample is retained in `settings.json`; these results do not
establish a hard 50-MiB cap or explain every environment-dependent allocation.

The 20-icon scale-1 smoke run passes, peaks at **32.47 MiB** total working set,
and confirms idle rendering stops. After the final build, a five-second normal
sample peaks at **30.99 MiB** total working set (**6.68 MiB** private working
set), with 0% sampled CPU. The preferred 30-MiB total-working-set target remains
slightly unmet. Reports and screenshots are under `out/reports/border-opacity/`.

## Follow-up: reveal on the display beneath the pointer

Settings > Behavior adds a default-enabled display-follow switch in English
and Chinese. Pausing for 120 ms in a three-physical-pixel bottom strip moves
the single Dock window to that display and reveals it without activating it.
Both the physical monitor bottom and the work-area bottom above a taskbar
qualify. Interior movement and brief edge passes do not relocate the Dock.
The edge keeps the Dock open until the pointer leaves; normal auto-hide then
resumes. Dock menus, Dock capture and held mouse buttons suspend migration.
Fullscreen avoidance is evaluated on the destination display before moving.

`[Dock] FollowMouseMonitor` defaults to 1. The existing Monitor preference is
the startup/fallback display, or the fixed display when following is disabled.
Temporary destinations stay in memory and do not rewrite that preference.
The same window recalculates work-area centering, DPI, icon size and surface
size on relocation. Existing settings, pins, tray and material behavior remain.

Background Raw Input mouse notifications arm a coalesced 16-ms one-shot
position check; a separate one-shot confirms the edge dwell. Testing exposed
raw input arriving before the cursor position was updated, so reading the
position immediately from a posted message could miss the final movement.
The deferred position check fixes that case without idle polling. Both
timers are stopped when the switch is disabled, and raw input is unregistered
on disable and shutdown. No per-display Dock or retained surface cache is added.

The model suite covers physical/work-area edges, negative coordinates,
unequal heights, vertically stacked displays, desktop gaps, exclusive bounds
and disabled edge thickness. The dedicated display script uses actual
SendInput motion, backups and normal shutdown; it verifies migration and
centering on the connected displays, edge dwell, focus preservation,
auto-hide reveal/hold/leave, menu and capture guards, destination fullscreen,
disabled behavior, restart persistence and repeated round trips. Captured
English/Chinese Behavior pages and layered Dock surfaces are under
`out/reports/monitor-follow/`.

Release and both CTest suites pass. On the connected pair of 2560x1440
displays, the dedicated script passes **150 checks**, including actual 96/120
DPI relocation, negative desktop coordinates, disabling follow while the
edge holds the Dock open, and a successfully activated fullscreen fixture on
the destination. Twelve round trips leave GDI at **26 -> 26** and USER at
**25 -> 25**; sampled idle CPU is 0% of one core. The mixed-DPI interaction
run peaks at **51.57 MiB** total working set. An earlier shorter version of
the scenario sampled **50.77 MiB**. These measurements exceed the preferred
50-MiB interaction target; no hard cap is claimed.

Settings regression passes **1481 checks** with **42.12 MiB** peak total
working set and stable GDI **27 -> 27** / USER **19 -> 19** across reopens.
Tray regression passes **219 checks** and independent border rendering
passes **34 checks**. Existing drag/pin/manager/migration regression passes
**55 checks**; Windows denied activation of that separate fullscreen fixture,
so that script records it as unexercised. The dedicated display suite's
activated destination fixture provides the fullscreen coverage for this run.
The 20-icon, scale-1 smoke run peaks at **32.20 MiB**, confirms idle rendering
stops, and samples 0% idle CPU.

A five-second sample of the final normal instance with the user's actual
pins peaks at **31.05 MiB** total working set (**6.73 MiB** private working
set), with 0% sampled CPU. The preferred 30-MiB total-working-set target is
still slightly unmet. The user's configuration and pins were restored and
their SHA-256 hashes verified against the pre-change originals; the updated
normal Release instance is running. Short measurements do not establish
long-duration stability or include DWM/GPU memory.
