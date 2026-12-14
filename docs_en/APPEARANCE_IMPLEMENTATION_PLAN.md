# Window Appearance Implementation Plan

## Goal and Status

Plan agreed 2026-12-03: independent configuration of panel background,
text, and font sizes, with behavior similar to DXLog.

- [x] I. Panel registry and inventory of existing default values.
- [x] II. Override model, validation, and local storage.
- [x] III. Shared application of colors and fonts.
- [x] IV. Semantic colors and readability.
- [x] V. Editor, preview, menu, and cancellation.
- [x] VI. Geometry, DPI, and performance.
- [ ] VII. Automated tests and manual acceptance.
  - [x] Automated tests, regressions, and 100/150/200% offscreen matrix.
  - [ ] Native Windows/Linux manual acceptance and monitor/DPI changes.
- [x] VIII. Integration, translations, and documentation.

Tests are created at every stage; stage VII also represents overall
acceptance. Stages I–VI, VIII, and the automated portion of stage VII are
complete.

The editor in Options > Window appearance and context menus provides
preview, save, reset, and cancel. Without overrides, the application
preserves the default colors and fonts. Geometry accounts for font metrics;
offscreen tests cover 100/150/200% scaling. Manual acceptance on
Windows/Linux, including moving between monitors, remains in stage VII.

## Scope and Behavior Contract

- For a panel: background, regular text, font size, preview, and reset.
- One editor available from Options > Window appearance and from the context
  menu.
- Existing colors and fonts remain the defaults. Adjustments to axis spacing,
  space for the Rate caption, and minimum band-map widths also work without
  overrides so text is not clipped.
- Settings are local to the workstation, shared across logs, and not
  synchronized.
- A/B entry forms and both band maps are independent, including while hidden.
- Appearance reset does not change docking; layout reset does not change
  appearance.
- The existing monospaced font family remains.
- Out of scope: profiles/themes, import/export, arbitrary QSS, styling of
  all configuration dialogs, and native system decorations.
- Proposed editor scope: 8–32 pt; confirm during ergonomics acceptance.
- The entry form has separate call-sign, exchange, and remaining-text sizes.

## I. Registry and Default Values

1. Create a panel registry with stable identifiers, translated names, and
   direct links to main widgets.
2. Do not use translated titles as keys or assume `objectName` uniqueness
   (both forms use `entryPanel`).
3. Collect default colors and fonts; distinguish regular text, headings,
   selection, and semantic colors. Values dependent on the system style
   remain style-dependent and are not replaced with an arbitrary color.
4. Account for sizes of different entry-form sections and custom-painted
   elements.
5. Do not add preference read/write or an editor yet.

| Identifier | Element |
|---|---|
| `recentQsos` | recent-QSO table |
| `entryA`, `entryB` | A/B QSO entry forms |
| `bandmapA` | additional Radio A band map |
| `bandmapB` | main band map; in SO1R it handles the active radio |
| `checkCall` | Check callsign matrix |
| `checkPartial` | Check partial |
| `neededSummary` | Needed QSO / Mult |
| `summary` | Summary |
| `rate` | Rate |
| `cluster` | DX Cluster announcements |
| `contestInfo` | contest information |
| `greyline` | Greyline |
| `networkStations` | network stations |
| `cwInput` | CW transmission window |
| `topStatus` | top score bar |

Acceptance: complete and unique IDs, separate A/B, names independent of
current-log data, no appearance or persistent-setting changes.

### Stage I Implementation

- `include/logger/ui/appearance_panel.h`: panel metadata, without a user
  preference model. `QPointer` protects widget references.
- `MainWindow::appearancePanels()`: read-only registry of 16 panels.
- Source names are marked for translation extraction; `displayName()` translates
  them on read, including after a language change in a running application.
- `defaultColors` and `defaultFonts` use stable, untranslated role keys.
  The presence of a key identifies the inventoried role of a panel. These
  are not saved-preference keys or options in a finished editor.
- Regular background/text and fonts are read from styled widgets, preserving
  system fonts where no explicit setting exists.
- Semantic roles describe existing QSS, element colors, and custom drawing.
  They remain in their existing use locations; switching them to a shared
  source occurs in stages III–IV.
- Entry forms: separate call sign, sent/received exchange, heading, caption,
  and information fonts; separate field, focus, and state-marker colors.
- Tables/lists: headings, selection, and panel-specific states. Summary also
  includes TOTAL and final score.
- Band maps, Rate, and Greyline include separate custom-drawing roles; the
  entire map color is not equated with its caption color.
- Two UI tests verify registry completeness/linkage, A/B independence after
  enabling SO2V, language changes, window reconstruction, font/palette
  consistency, and actual dupe/invalid-QSO colors.

### Stage I Verification (2026-12-03)

- Built `ui_tests` and `contest_logger` with the `debug` preset under WSL.
- New tests and direct regressions: **9 passed, 0 failed** (including
  init/cleanup and two multiplier-test variants).
- Full `ui_tests` run: **87 passed, 6 failed**. All six failures were also
  reproduced after temporarily disabling the `registerAppearancePanels()`
  call and then after restoring registration and rerunning targeted tests.
  They are outside stage I scope:
  - `bandmapNewMultiplierFilterAndMatrixUpdate`;
  - `neededSummaryCountsNewQsosAndMultipliers`;
  - `bandmapBlacklistAndAggregatesSpotSources`;
  - `callCompletionUsesLoggedCallsWithoutReplacingInput`;
  - `editDialogValidatesAndSaves`;
  - `openLogActionOpensIndependentFile`.
- `git diff --check`: no errors.
- No Windows/Linux visual acceptance or DPI scaling tests were performed;
  these remain part of stages VI–VII.

## II. Model and Storage

1. Add a small `appearance_settings.h/.cpp` module in the UI layer, using
   registry metadata; no theme library.
2. Store only user overrides. Missing key means the default value, and reset
   removes the override.
3. Use `QSettings`, not SQLite or `LogSettings`.
4. Example keys:

   ```text
   ui/appearance/summary/background
   ui/appearance/summary/foreground
   ui/appearance/summary/fontPointSize
   ui/appearance/entryA/callsignPointSize
   ui/appearance/entryA/receivedExchangePointSize
   ui/appearance/checkPartial/dupeForeground
   ```

5. Validate colors, types, and size range; replace corrupted values with
   defaults and emit a diagnostic.
6. Save with `sync()` and verify `status()`; show an error to the user.
   Do not report success or close the editor after failed save.
7. Do not restore old `ui/colorPalette`.

Acceptance: save/read/reset and explicit errors, with no database/protocol
migration.

### Stage II Implementation

- `include/logger/ui/appearance_settings.h` and
  `src/ui/appearance_settings.cpp` in `logger_ui`: the
  `PanelAppearanceOverrides` model, `AppearanceOverrides` map, read/write,
  and effective-appearance calculation.
- Color overrides use `QColor`; font sizes use `int`. Default fonts remain in
  metadata. The resolver preserves their family and attributes, changing only
  selected sizes within 8–32 pt.
- Colors are stored as `#AARRGGBB`, preserving the alpha channel.
  The text-role size key is `fontPointSize`; other roles use
  `<role>PointSize` (for example, `callsignPointSize`,
  `sentExchangePointSize`, `receivedExchangePointSize`). IDs and roles are
  language-independent.
- Deleting a role/panel or clearing the map resets it. Saving replaces only
  the `ui/appearance` namespace, removing absent overrides while leaving
  window layout and other settings unchanged.
- Reading skips corrupted/unknown entries with per-key diagnostics; it
  preserves valid overrides and neither repairs nor removes entries.
  Missing overrides resolve to registry defaults.
- Boolean, floating-point, fractional, out-of-range, and integer-overflow
  sizes are rejected. Saving validates the entire map before changing it.
- A fatal read error does not replace the output model. An access/write error
  returns `false` and a translated message after checking `status()`.
  The API requires `QSettings` in the main group. It does not promise
  `QSettings` transactionality during write failure.
- No automatic startup loading, style overlays, or dialogs were added;
  GUI integration and messages remain stages III–V.

### Stage II Verification (2026-12-03)

- Built `ui_tests` and `contest_logger` with the `debug` preset under WSL.
- Targeted tests: **24 passed, 0 failed** (with init/cleanup).
  They cover save/read/reset, 12 invalid-entry variants, rejection of an
  invalid model before save, fatal read/write errors, alpha preservation,
  A/B independence, and no changes to settings outside appearance.
- The resolver preserves font attributes and does not modify widgets.
  Additional regressions cover the panel registry, language changes, removal
  of the old global palette, separate CQ WW/IARU multipliers, and appending a
  QSO.
- I/O errors are tested on separate temporary files; a write lock is caused
  by a regular file in the directory location, independently of user
  permissions.
- `git diff --check`: no errors.
- The full UI suite was not rerun. Six known failures described in stage I
  remain outside this change.

## III. Applying the Appearance

1. Integrate values with `dxlogStyleSheet()`, preserving layout rules.
2. Handle panel background, viewport, empty table area, headings, and corner
   buttons.
3. Restrict selectors to the panel; remove only conflicting local overrides.
4. Set `QPalette` roles used by custom `paintEvent` implementations.
5. Preserve different sizes and weights; do not unconditionally set one font
   on all descendants.
6. Enable settings during field creation after contest changes and incremental
   updates to QSOs, Check partial, band maps, Summary, and Rate.
7. Regular entries should use the panel's base text color instead of forcing,
   for example, white on every refresh.

Acceptance: appearance remains after a new QSO, spot, band or contest change.

### Stage III Implementation

- `appearance_style.h/.cpp`: QSS scoped by `appearancePanelId`, covering
  backgrounds, regular text, viewports, table headings and corners, entry
  forms, Summary results, and CW messages. It does not change docking rules.
- Application startup loads preferences after panel registration and before
  loading data. Invalid entries are reported in the log and on the status bar
  for 15 seconds; valid entries remain in effect.
- `MainWindow::applyAppearanceOverrides()` validates the entire map before
  changing it, applies only changed panels, and does not save preferences.
  An empty map restores default fonts, colors, and no local QSS.
- Explicit widget bindings to font roles preserve family, weights, and separate
  call-sign, exchange, caption, and heading sizes. The base size also covers
  roles with the same default size and custom-painted text; an explicit role
  override takes precedence.
- The base background covers the axis/chart background and default-compatible
  headings. Regular-text color also covers regular details and axis/chart
  descriptions. Semantic colors remain separate.
- Custom `paintEvent` implementations in Greyline, band-map axes, and Rate use
  resolved color-role maps instead of relying exclusively on `QPalette`.
  This preserves distinct map layers, lines, and chart bars.
- List/table elements remember appearance roles. They can be repainted without
  rebuilding QSOs, spot lists, or scoring; refreshes create subsequent
  elements with current roles. Typed call signs, cursor position, selected
  element, and element identity are preserved.
- Rebuilt exchange fields receive current fonts and widths; row heights account
  for font changes. Full geometry acceptance, axis captions, and DPI remain in
  stage VI.
- No editor or contrast warning was added. Appearance changes do not save QSOs,
  recalculate the score, or change the network protocol.

### Stage III Verification

- Built `ui_tests` and `contest_logger` with the `debug` preset under WSL.
- Targeted tests: **29 passed, 0 failed** (with init/cleanup).
  Four new integration tests cover startup and diagnostics, all 16 panels,
  A/B independence, form rebuilding, appending a QSO, Check partial, band-map,
  cluster and Summary refreshes, dock detachment, change/reset without data
  loss, and pixels in rendered maps and charts. Regressions include a log with
  2000 QSOs.
- Full UI run: **106 passed, 6 failed**. The failures are the same six tests
  reproduced without appearance integration in stage I; no new failures
  appeared.
- GUI tests run in `offscreen` mode; they do not replace manual acceptance of
  appearance on Windows/Linux and under varied DPI settings in stages VI–VII.

## IV. Semantic Roles and Contrast

- Check partial/band maps: dupe, worked call sign, new multiplier.
- Log: invalid QSO and selection.
- Summary: active band, TOTAL, final score.
- Entry forms: activity, focus, DUPE, NEW MULT.
- Other: headings and panel-appropriate warnings.

Expose roles in the Advanced section only where applicable. Preserve
selection readability even with semantic colors, strike through invalid
QSOs, and use textual warning markers. Warn for regular-text contrast below
4.5:1 without blocking selection. Do not repaint every map layer or chart bar
with the base text color; these are separate custom-drawing roles.

Stage boundary: stage IV prepares translated metadata for available roles,
state application, and nonblocking contrast diagnostics. The Advanced section
inside the dialog is developed together with the editor in stage V. Do not
add a separate temporary editor in stage IV.

### Stage IV Implementation

- `AppearancePanel::colorRoles()` exposes ordered, translated descriptions
  only for roles supported by the panel. Background and regular text are basic;
  remaining roles are marked advanced for the stage-V editor. Existing
  preference keys remain unchanged.
- Check callsign role names retain historical mapping:
  `workedForeground`/`workedBackground` mean a new multiplier, while
  `multiplierForeground` means a call sign worked on another band/mode.
  Saved keys were not renamed.
- Added the entry-form role `workedBandForeground`: a marker for the worked
  current band uses preferences even when appearance changes during operation,
  without requerying the log.
- Local `::item:selected` rules take precedence over semantic element rendering brushes
  and old cluster rules. Selection retains its own color pair even without
  focus, while preserving invalid-QSO strikethrough and base color.
- `appearanceContrastRatio()` calculates sRGB contrast with linearized
  components and alpha compositing of text and background. Fields and custom
  drawing account for the panel surface beneath their background.
- `appearanceContrastWarnings()` checks changed-from-default pairs of regular
  text, fields/focus, sent exchange, selection, spot details, and axis/chart
  descriptions. The threshold is **4.5:1**, independent of font size. This is
  not a complete audit of all semantic-color combinations.
- `MainWindow::appearanceWarnings()` exposes diagnostics to the future editor.
  New warnings are logged and shown for 15 seconds on the status bar when
  preferences are applied and after restart. They do not block application or
  saving and do not change selected colors. Repeating the same warnings does
  not generate another message; reset removes the warning it created and does not
  display a delayed, stale warning.
- Preserved DUPE/NEW MULT text, worked-spot italics, invalid-QSO
  strikethrough, separate Greyline layers, and Rate bars. No editor, database
  migration, or appearance synchronization was added.

### Stage IV Verification

- Built `ui_tests` and `contest_logger` with the `debug` preset under WSL.
- Targeted tests: **40 passed, 0 failed** (with init/cleanup).
- Full UI run after final transparent-field support: **117 passed, 6 failed**.
  They are the same six failures described and reproduced without appearance
  integration in stage I.
- New tests cover completeness and translations of role metadata, eight
  numerical contrast variants (including threshold vicinity and alpha),
  nonblocking save/restart, transparent-field background, reset before warning
  emission, and DUPE/NEW MULT/worked-on-another-band transitions.
- Pixel tests confirm invalid-QSO selection colors with and without focus,
  cluster selection, worked-band color, separate land/ocean colors, and chart-
  bar colors.
- Visual acceptance on Windows/Linux and at varied DPI remains in VI–VII.

## V. Editor and Approval Cycle

Add `appearance_dialog.h/.cpp`: panel list, colors, sizes, advanced options,
preview, and Window Defaults / Defaults for All. Extend the existing context
menu instead of replacing QSO, spot, and text-edit operations.

- Open: copy of the most recently approved settings.
- Change: preview on the real panels, with no save.
- Change selected panel: preserve working changes on other panels.
- Apply: save all changes and establish a new rollback point.
- OK: save and close only after success.
- Cancel, Escape, close button: return to the most recently approved state.
- Reset: working change, also subject to cancellation.
- Data refresh while the editor is open: use the preview state.

Acceptance: no accidental save and correct cancellation of changes across
multiple panels.

### Stage V Implementation

- `appearance_dialog.h/.cpp`: a single nonmodal editor for 16 panels, panel
  list, basic 8–32 pt colors and fonts, and a collapsible Advanced section
  with panel-specific roles. The list and form are scrollable; the initial
  window size accounts for available screen space.
- Access from Options > Window appearance and a panel context menu. Text-field
  menus preserve standard operations (for example, Copy/Paste), and QSO menus
  preserve editing, invalidate/restore, and delete. New exchange fields after
  contest changes receive the same handling. Reopening activates the existing
  editor and specified panel.
- `m_committed` and `m_draft` are separate copies of current overrides.
  Changes across multiple panels remain in the working model when switching
  the list. Preview uses the existing API without saving preferences.
  Inherited control values are also updated.
- The color palette supports alpha and preview during a color change, not only
  after closing the palette. Cancelling the palette itself restores the prior
  working model, including the absence of an explicit override.
- Apply saves the entire working model and establishes a new rollback point.
  OK closes only after save success. Cancel, Escape, and close return to the
  last approval, not necessarily to the state at opening. Closing the main
  window also cancels an unsaved preview.
- Defaults are available for a role, selected panel, and all panels. They remove
  overrides in the working model and are therefore cancelable; they do not
  change docking. Roles without their own override may inherit the panel's base
  color/size.
- Invalid color text is retained and reported in the editor; it blocks OK/
  Apply and switching panels until corrected or reset. Cancel remains
  available. Contrast warnings have a separate scrollable field and do not
  block saving.
- A save error leaves the window open and does not move the rollback point.
  Retry uses a new `QSettings` instance so a previous error status does not
  block saving after access is repaired. The QSettings transaction limitations
  described in stage II remain.
- Polish labels also update in the open editor without losing the working
  model, selected panel, or Advanced-section state.
- Fixed CMake source registration: removed duplication of the metadata module
  and added it with the dialog to translation extraction.

### Stage V Verification

- Built `ui_tests` and `contest_logger` with the `debug` preset under WSL.
- Targeted tests: **48 passed, 0 failed** (with init/cleanup).
- Full UI run after palette-preview completion and floating-dock behavior test:
  **125 passed, 6 failed**. The failures are the same six tests described and
  reproduced without appearance integration in stage I.
- New cases cover Cancel/Escape/close button/main-window close, no save during
  preview, saving a QSO with the editor open, Apply and subsequent Cancel,
  reset role/panel/all, restart, floating-dock preservation, invalid colors,
  save error and retry, standard copy operations, QSO and dynamic-field menus,
  alpha, preview and palette cancellation, and language changes.
- Native Windows/Linux visual acceptance, geometry of every panel at boundary
  fonts, and 100/150/200% DPI still require stages VI–VII.

## VI. Geometry and Performance

Recalculate table-row/header heights, field widths, minimum label sizes,
descriptions, band-map-axis hit-testing, and space for Rate captions.
Update only the changed panel, including floating panels and the CW window.
Preserve focus, entered data, scrolling, and selection.
Do not recalculate scoring, reload QSOs from the database, or fit every
column to every record on every control move.
At large fonts, scrolling is allowed; text overlap is not.

### Stage VI Implementation

- Table rows account for the largest font used by elements, including separate
  invalid-QSO and worked-spot roles. At 8 pt, the minimum section height is
  also reduced instead of retaining a larger style constraint. Headings use
  their own font.
- Column widths change according to font and heading metrics, without scanning
  every record with `resizeColumnsToContents()` during preview. Minima also
  account for headings created after preference loading, contest changes, or
  language changes.
- Band maps determine four-column widths from available space, heading metrics,
  and typical values. They respond to viewport changes, including when dock
  boundaries move or in floating windows.
- Exchange fields account for font metrics, margins, and style border.
  Band/mode selectors, call sign, contacted-station information, and state markers
  have font-dependent minima, without rebuilding the form.
- Panel containers, forms, and CW receive scrolling when fonts are enlarged.
  They are created during registration, without switching widgets during
  preview and without changing stable panel roots. Default fonts inherited by
  headings remain preserved after adding the viewport. Tables use their own
  scrollbars, including Summary at large fonts; reset restores the previous
  scrollbar policy.
- The band-map axis reserves space for title, frequency captions, full call-sign
  width, and bold highlighting. The number of ticks and available label columns
  depends on metrics and space. A shared rectangle layout handles drawing,
  clicks, and tooltips: two stations at the same frequency can be selected
  through their own labels. Where space is lacking, labels are omitted rather
  than overlaid; markers remain visible. Zoom and station selection are
  preserved.
- The Rate caption wraps in a dedicated area; minimum height accounts for the
  full caption and at least 32 logical pixels for bars.
- Preview does not reset identical QSS/fonts and changes element rendering brushes and
  fonts only for changed roles. Color alone does not scale columns or rows.
  An identical model is skipped.
- Scrolling is replayed after all change and parent-layout operations, including
  when an enlarged form changes the log-table height. The log bottom endpoint,
  Check partial wrapped-list anchor, selection, element identity, focus, text,
  cursor, and field-selection range are preserved. There is no reread of QSOs
  or score recalculation.
- Direct preview remains instead of adding delay/debounce: a measured series of
  changes has ample margin in the performance test, and Apply/Cancel do not
  require draining pending changes.

### Stage VI Verification

- Build `ui_tests` and `contest_logger`: successful under WSL/Qt 6.
- New cases at 8/32 pt cover every role for all 16 panels, floating Summary,
  hidden form B, form and CW scrolling, independently larger heading/invalid-
  QSO fonts, restart, and CQ WW with dynamic multiplier columns.
- Custom-painting test verifies Rate bar/caption pixels, no overlap,
  click/double-click labels for stations with the same frequency, and zoom
  preservation after font change.
- An approximately 2000-QSO test (1000 visible rows) verifies model-data
  stability after selection-only changes, no model reset or SQLite writes,
  element identity, result, focus, cursor, selected text, scrolling and table
  bottom, and Check partial anchor after layout changes.
- Local measurement: **32 color changes + 6 font changes: 231 ms**
  (regression threshold **5000 ms**); appending a QSO: average **20.85 ms**,
  worst case **25 ms**. This is a concrete-environment measurement, not a
  guarantee of time on every computer.
- Full UI at `QT_SCALE_FACTOR=1`: **129 passed, 6 failed**. Failures are only
  the six earlier stage-I issues.
- Separate offscreen processes at `QT_SCALE_FACTOR=1.5` and `2`:
  **14 passed, 0 failed** each for geometry, custom painting, state, editor,
  restart, and performance.
- Offscreen tests do not replace manual native-decoration acceptance,
  every SO1R/SO2V/SO2R layout, real displays, or DPI changes when moving a
  window. This remains stage VII.

## VII. Tests and Acceptance

Extend existing `tests/test_main_window_ui.cpp` and isolated QSettings.

1. Panel and A/B independence.
2. Persistence after restart and log change.
3. Preview, Cancel, Apply, further change, and another Cancel.
4. Reset one/all panels without changing docking.
5. Update QSOs, spots, and rebuild forms without losing settings.
6. Duplicate, multiplier, invalid QSO, and selection.
7. Invalid colors, sizes, and save error.
8. Geometry at large fonts.
9. Polish names and ID stability after language change.
10. No old global palette menu remains.

Run new tests and direct regressions first, then the full `ui_tests`.
Do not add a new framework. Manual acceptance: Windows/Linux,
DPI 100/150/200%, boundary fonts, light/dark backgrounds, floating/hidden
docks, SO1R/SO2V/SO2R, and CQ WW/IARU with separate multiplier columns.

### Stage VII Implementation Status

The automated portion is complete. Existing Qt Test tests were extended
without a new framework or changes to the six earlier unrelated failures.

| Requirement | Automated Coverage |
|---|---|
| 1. Panel/A/B independence | `appearanceOperatingModesKeepIndependentPanels`: SO1R/SO2V/SO2R, light and dark backgrounds, opposite 8/32 pt fonts for A/B forms and band maps; hidden B, floating Summary, and hidden Cluster. |
| 2. Restart and log change | `appearanceSurvivesLogFileChanges`: two independent SQLite files, Serial Sprint/CQ WW profile change with the editor open, working-preview preservation, cancellation, restart, and layout reset. `newLogActionCreatesLogWithStationCallsign` also verifies that a new log has no local preferences in that log's settings. |
| 3. Preview and rollback point | `appearanceEditorPreviewAndCancel`, `appearanceEditorApplyResetAndAccept`: Cancel/Escape/X, Apply, further changes, and return to most recently approved values. |
| 4. Resets | Editor and operating-mode tests verify role/panel/all reset without docking, visibility, or CW-text changes; the file-change test also verifies layout reset without appearance change. |
| 5. Data refresh | `appearancePreferencesLoadAndSurviveRebuilds`, `appearanceCanBeAppliedAndResetWithoutReloadingData`, and new file-change/scoring cases: QSOs, spots, dynamic fields, and headings preserve settings. |
| 6. Semantic states | `appearanceSemanticStatesAndSelection`, `appearanceColorsReachCustomPainters`: dupe, new multiplier, invalid QSO, worked spot, and selection. |
| 7. Validation and errors | `appearanceSettingsRejectsInvalidStoredValues`, `appearanceSettingsRejectsInvalidOverrides`, `appearanceSettingsReportsStorageErrors`, `appearanceEditorValidationAndWriteFailure`, and reporting of invalid preferences at startup. |
| 8. Geometry and performance | `appearanceGeometryAtFontLimits`, `appearancePainterGeometryAndHitTesting`, `scoreSummarySeparatesMultiplierDefinitions` (CQ WW/IARU also at 32 pt), `loggingStaysFastWithTwoThousandQsos` (5000 ms preview-series threshold, model preservation, and no SQLite writes). |
| 9. Language and stable IDs | `appearanceRegistryTracksIndependentPanelsAndLanguage`, `appearanceRolesAreApplicableAndTranslated`, `appearanceEditorPickerAndLanguage`. |
| 10. Removed global palette | `colorPaletteOptionIsRemoved`. |

The tests detected and helped correct two problems:

- After changing profiles, dynamic IARU Summary headings at 32 pt could remain
  narrower than the calculated minimum. The update explicitly enlarges existing
  heading sections; it does not scan QSO records.
- Layout reset with large fonts could end in a Qt SIGSEGV while splitting docks again
  previously removed docks. It now restores the saved default dock layout
  from window construction via `restoreState()`, instead of removing and
  splitting every dock again. Appearance remains independent; layout restoration
  errors have an explicit message.

### Stage VII Automated Verification Results

Environment: Linux under WSL, Qt 6.10.2, GCC 15.2, Qt platform `offscreen`.

- Build `ui_tests` and `contest_logger`: successful.
- All appearance tests and directly related palette, scoring, log creation,
  and performance tests, in separate processes for `QT_SCALE_FACTOR=1`,
  `1.5`, `2`: **60 passed, 0 failed** each time.
- Same set with AddressSanitizer at scale 1:
  **60 passed, 0 failed**, no memory-error reports;
  leak checking disabled (`detect_leaks=0`).
- File-change/restart/layout-reset case: eight additional successful runs of
  the normal build, without the sanitizer.
- Full UI at scale 1: **138 passed, 6 failed**. The failures remain as before
  appearance implementation:
  `bandmapNewMultiplierFilterAndMatrixUpdate`,
  `neededSummaryCountsNewQsosAndMultipliers`,
  `bandmapBlacklistAndAggregatesSpotSources`,
  `callCompletionUsesLoggedCallsWithoutReplacingInput`,
  `editDialogValidatesAndSaves`,
  `openLogActionOpensIndependentFile`.

### Remaining Manual Acceptance

Native Windows or Linux acceptance with a visible application window was not
performed. In this environment, access to such a window could not be confirmed;
offscreen tests are not a substitute. Stage VII remains open for the following
matrix on both platforms:

- [ ] Screens at 100/150/200%, fonts 8/32 pt, and light/dark backgrounds:
  readability, scrolling, field boundaries, headings, axis labels, and Rate
  caption.
- [ ] SO1R/SO2V/SO2R: separate A/B, focus, CW text, shortcuts, and appearance
  preview.
- [ ] Docked, floating, and hidden docks: preview, appearance reset, layout
  reset, close, and restart.
- [ ] CQ WW and IARU: separate multiplier-type columns at 32 pt, log switching
  with the editor open, and cancellation of changes.
- [ ] Moving between monitors with different DPI, native decorations,
  color-picker window behavior, and file-selection dialogs.

## VIII. Integration and Documentation

- `main_window.h/.cpp`: registry, settings integration, refresh, and geometry.
- `CMakeLists.txt`: new sources in `logger_ui`, translation extraction.
- `translations/contest_logger_pl.ts`: new Polish text.
- [USER_GUIDE.md](./USER_GUIDE.md): operation, save, and reset.
- [ARCHITECTURE.md](./ARCHITECTURE.md): model and local storage.
- [FUNKCJONALNOSCI.en.md](../FUNKCJONALNOSCI.en.md): implemented features only.
- [TODO.md](../TODO.md): actual progress and remaining extensions.

### Stage VIII Implementation Status

- Panel, settings, style, and editor modules are in `logger_ui`; sources and
  translation headers are included in CMake. The GUI and UI tests use the same
  QM directory.
- Qt `lupdate` extraction audit: **127 appearance messages**, all with
  completed Polish translations and consistent substitution markers.
  The work was not extended to untranslated portions of the remaining GUI.
- Updated the manual, architecture, build instructions, README, feature list,
  and TODO. Default colors/fonts, log format, and local preference format were
  not changed.
- The plan is available in the built-in Help. A feature list and TODO were also
  included so relative links from the plan work offline. The manual opens by
  filename regardless of document order. Each switch sets the proper Markdown
  source link.
- Build `ui_tests`, `contest_logger`, and `contest_logger_server`: successful.
  Targeted Help, Polish-catalog restart, registry, role, and editor tests:
  **7 passed, 0 failed**.
- The Help test covers seven documents, opening the plan, relative links to the
  TODO/feature list, and return to the manual. The CMake test installation
  verifies presence and consistency of supplied documentation.

Completing VIII does not close the manual portion of VII or approve appearance
on all target displays and platforms.

Technical order: registry → storage → application → semantic roles →
geometry → editor/menu → full verification → documentation.
Implementation, integration, and documentation are complete; manual editor
and panel acceptance remains stage VII.
