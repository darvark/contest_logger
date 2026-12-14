# Application Architecture

Contest Logger is a C++20 application built with CMake and based on Qt 6.
The shared `logger_core` library provides domain logic, persistent storage,
radio integrations, and network services. It is used by two independent
programs: the graphical interface `contest_logger` and the headless server
`contest_logger_server`.

## Runtime architecture

```mermaid
flowchart LR
    OP["Operator"]
    GUI["contest_logger<br/>src/main.cpp"]
    UI["logger_ui<br/>main window and dialogs"]
    CORE["logger_core<br/>shared logic and services"]
    LOCAL[("Local SQLite<br/>logs, configuration, spots")]

    RADIO["Radio CAT<br/>Hamlib / Mock"]
    CW["CW keyer<br/>Hamlib / cwdaemon / Mock"]
    OTRSP["SO2R controller<br/>OTRSP / serial / TCP"]
    CLUSTER["DX Cluster<br/>TCP / Telnet"]

    SYNC_CLIENT["Synchronization client"]
    TRANSPORT["Trusted TCP<br/>no TLS or login"]
    SERVER["contest_logger_server<br/>src/server_main.cpp"]
    SYNC_SERVER["Synchronization server"]
    CENTRAL_REPO["CentralRepository"]
    CENTRAL_DB[("Central SQLite")]

    DEFINITIONS["Contest definitions<br/>YAML"]
    SUPPORT["Support data<br/>wl_cty.dat, call history, master.cpy"]
    EXTERNAL["External libraries<br/>Qt 6, yaml-cpp, SQLite"]

    OP --> GUI --> UI --> CORE
    CORE --> LOCAL
    CORE --> RADIO
    CORE --> CW
    CORE --> CLUSTER
    UI --> OTRSP
    CORE --> SYNC_CLIENT --> TRANSPORT --> SYNC_SERVER
    SERVER --> CORE
    SYNC_SERVER --> CENTRAL_REPO --> CENTRAL_DB
    CORE --> DEFINITIONS
    CORE --> SUPPORT
    CORE --> EXTERNAL
```

The graphical interface and server use separate SQLite databases. The client
does not open the central database file; it communicates through trusted TCP
without encryption or client authentication. In the current GUI Client/Host
and CLI server paths, every connected station receives read and write access;
the LAN/VPN network and firewall are the only access boundary. The connection
must remain in a trusted, closed network and must not be exposed to the Internet.
The CLI server and GUI-hosted Host are separate operating modes and must not be
run simultaneously against the same data directory. In local mode, network
synchronization is not required.

## SO2R control through OTRSP

The optional `OtrspController` runs in a dedicated thread and connects the GUI
to the controller through a serial port or TCP. `MainWindow` forwards TX/RX
selection based on the active QSO panel and band/mode changes; AUX mapping can
set an external output for each radio and band. When transmit verification is
enabled before CW transmission, an expected `?TX` confirmation is required;
timeout, disconnect, or mismatched focus blocks forwarding CW to the keyer.
OTRSP does not control a rotor, PTT, or audio in this application.

## CW transmission coordination

In network mode, `MainWindow` obtains a lease for the announced band from
`SyncServer` before forwarding CW to the keyer: through `SyncClient`, or
directly when the GUI is the Host. The server assigns the band to one session
within its process, independently of the log, and returns the station name when
denying it. The lease is renewed while the queue is active; expiration and a
10-second protection period after startup limit failure effects.

Before sending the next message, `CwKeyerWorker` checks the local grant deadline
and queue generation. If the grant is lost, pending messages are canceled,
while one currently being sent may finish. Network grant consent is not required
in local mode. Coordination does not cover manual PTT, older clients, or
external software; the estimated TX end and finite lease timeout do not guarantee
RF-path safety. Limitations are described in the
[user guide](USER_GUIDE.md#cw-transmission-coordination).

## Panel appearance metadata

`MainWindow::appearancePanels()` provides a registry of 16 interface elements
(`AppearancePanel` in `include/logger/ui/appearance_panel.h`). Each entry
binds a stable ID to a widget through `QPointer`, a name translated on read,
and default colors and fonts. Forms A/B have separate IDs despite a shared
`objectName`. Bandmap IDs identify panels, not the currently controlled radio:
`bandmapA` is an additional Radio A panel, while `bandmapB` is the main panel
also used in SO1R.

The registry is created once after the widgets are created and before data is
refreshed. System-style-dependent values are read after style polishing;
semantic colors from QSS, element brushes, and custom painting are described by
separate roles. The registry is inventory only: it does not apply styles, save
preferences, or add a configuration menu. The mechanism contract and acceptance
state are described in the [window appearance plan](./APPEARANCE_IMPLEMENTATION_PLAN.md).

### Overrides model and local storage

The `appearance_settings.h/.cpp` module in `logger_ui` defines
`AppearanceOverrides`: a map from panel ID to colors and font sizes. The model
contains only explicit overrides, not a copy of the default settings. Removing
a role or panel or clearing the map means the corresponding reset.

`resolvePanelAppearance()` combines panel metadata with overrides without
modifying widgets. In fonts it changes only the size, preserving family,
bold, italic, and strike-through. The allowed size is 8–32 pt. Unknown roles
and invalid values are reported through an error result.

`loadAppearanceSettings()` and `saveAppearanceSettings()` accept `QSettings`
in the main group. They use only the `ui/appearance/<panelId>/` namespace.
Colors are saved as `#AARRGGBB`; the `text` font size role is under
`fontPointSize`, and other roles use `<role>PointSize`, for example
`receivedExchangePointSize`. Reading accepts a valid `QColor`, color names/text,
and integer sizes saved numerically or as text, but not Boolean or floating-point
values.

Reading rejects malformed/unknown entries with a diagnostic list and retains
the remaining overrides. It does not repair the file automatically. An access
or file-format error returns `false` and a message without replacing the output
model. Saving validates the entire map before making changes, replaces only the
appearance namespace, calls `sync()`, and checks `status()`. Save errors are
explicit; `QSettings` is not a database transaction. Other settings are not
deleted. The module does not touch SQLite, synchronization, or
`ui/colorPalette`.

### Applying appearance in the GUI

After panel registration and before loading data, `loadWindowAppearance()`
loads local overrides. Diagnostics are written to the log and shown in the status
bar for 15 seconds, without a modal window or automatic removal of invalid
entries. No overrides preserve the existing appearance.

`MainWindow::applyAppearanceOverrides()` first validates the full model, then
swaps resolved values and updates only changed panels. It does not save
settings, reload QSOs, or recalculate the score. An empty map resets appearance,
not dock layout. The editor described below uses this API for preview and
restoring the approved state.

`appearance_style.h/.cpp` creates QSS scoped by the `appearancePanelId`
property, including for table viewports, headers, and corners. Fonts are applied
only to widgets marked with a role, not unconditionally to all descendants.
New exchange fields receive current roles during `rebuildQsoForm()`. Rows account
for the largest font role, and headers use an independent metric. Fields and
selectors use text and style metrics instead of relying exclusively on fixed
widths.

The base font size propagates to roles with a matching default size, the invalid-
QSO role, and the axis/chart role. Base colors cover normal details, background,
and custom-painted descriptions; a header inherits a background only if its
default color was the same. An explicit role value takes precedence, and
semantic colors such as duplicate colors are not replaced by ordinary text.

List and table elements store role keys in `Qt::UserRole + 100` through `+102`.
Shared functions style new elements and update existing elements in place,
preserving selection and element identity. The greyline, bandmap axis, and Rate
chart use resolved-color maps in `paintEvent`, so they do not identify all
layers with a single `QPalette` role.

### Geometry, scaling, and refresh

Scroll containers are created during panel registration, before preferences are
loaded. They preserve existing roots, IDs, inherited fonts, and default size
hints. With custom fonts they allow panel shrinking and content scrolling,
including A/B forms, floating docks, and CW. Tables use their own scrolling;
with larger fonts Summary does not block the horizontal bar. Reset restores the
previous policy.

Preview compares models, QSS, fonts, and element roles. Color alone does not
recalculate geometry. Font changes scale columns and calculate minima from
headers, without fully fitting every row. Dynamic headers explicitly enlarge
existing sections smaller than the minimum, including for IARU at 32 pt. Data
reading and score calculation are not part of this path. Only after the entire
package is applied and parents are laid out is scrolling restored: including the
end of the log and anchor of a wrapped list when another panel has changed
available space. Fields and model elements are not rebuilt; focus, cursor, and
selection are preserved.

The bandmap axis uses `contentsRect()` determined from font metrics and shared
label rectangles for drawing and hit-testing. Scale ticks do not become denser
than the available height, and labels for the same frequency occupy separate
columns. When space is insufficient, labels are omitted rather than markers.
Rate has a separate, wrapped caption area and a minimum of 32 logical pixels
per bar. Dimensions are not manually multiplied by DPR.

Offscreen tests cover 8/32 pt fonts, 100/150/200% scaling, about 2000 QSOs,
SO1R/SO2V/SO2R modes, switching log files with the editor open, and CQ WW/IARU
with dynamic columns. Layout reset uses the default docking state saved with
`saveState(2)` during window construction, before restoring the user's layout.
`restoreState()` avoids repeatedly deleting and dividing all docks; it does not
change appearance overrides. A restore error is reported in the status bar
without saving the bad layout. Native Windows/Linux acceptance and moving
between monitors with different DPI remain separate verification stages.

### Semantic roles and contrast

`AppearancePanel::colorRoles()` (`appearance_panel.cpp`) returns only roles
present in `defaultColors`, with names translated on read.
`background`/`foreground` are basic; the remainder have `advanced=true` for use
in the editor's Advanced section. Metadata does not extend the accepted-key
set. Historical IDs in Check callsign are retained: `workedForeground`/
`workedBackground` describe a newly earned multiplier, while
`multiplierForeground` describes an already counted callsign; labels reflect
the distinction.

QSS selection includes `::item:selected`, even without focus. It overrides
element colors at render time but not role data, italic text, or strike-through.
The form has an additional `workedBandForeground` role. The raw worked-band list
remains in the label property, allowing rich text to be restored after a color
change without rescanning QSOs.

`appearanceContrastRatio()` accepts valid text/background colors and an
opaque surface beneath the panel. It composites alpha in sRGB, then calculates
relative luminance and the WCAG ratio. `appearanceContrastWarnings()` returns
translated warnings for changed pairs of ordinary text, fields/focus, sent
exchange, selection, and axis/chart descriptions below 4.5:1. For internal
element backgrounds it accounts for the panel surface. It does not report
unchanged defaults or correct colors automatically; it is not a complete audit
of every semantic role.

`MainWindow::appearanceWarnings()` calculates the current list for the GUI.
`applyAppearanceOverrides()` reports changes to a non-empty list through
`qWarning` and the status bar. A warning is not a validation error: application
and saving remain allowed. A pending message checks whether the list is still
current so it is not shown after a reset. Reset removes only its own status-bar
message, not other operator messages.

### Editor and approval cycle

`AppearanceDialog` is a single non-modal dialog per `MainWindow`, tracked by
`QPointer`. `configureAppearance()` opens it from Options or the context menu
and selects a panel by stable ID; calling it again activates the existing
instance. The editor is not itself a panel subject to styling.

`MainWindow::appearanceOverrides()` provides the current model as read-only.
The dialog holds approved and working copies. Controls modify the working model
and call `applyAppearanceOverrides()` without saving. Apply/OK use
`saveAppearanceSettings()` and advance the return point only after success.
Creating a new `QSettings` object for each attempt permits retrying after an
access error. A contrast warning is not an error.

`reject()` restores the approved model for Cancel/Escape/the close button.
`MainWindow::closeEvent()` discards an open preview before saving layout and
closing. Reset for a role/panel/all removes the corresponding overrides only
from the working model. A save error leaves the dialog open; diagnostics are
explicit in the dialog and log. `QSettings` still does not guarantee a
transaction if saving fails, as defined by the settings-module contract.

Controls are created from panel metadata. Raw invalid colors are retained
separately, blocking saving and panel changes but not cancellation. Changing
base values synchronizes displayed values for inherited roles.
`QColorDialog::currentColorChanged` provides a live preview of color and alpha;
canceling the palette restores its previous working model.

Text menus are built with `createStandardContextMenu()` and extended with
appearance, rather than replaced by an empty menu. The custom QSO menu is
extended separately. New exchange-field bindings are created in
`rebuildQsoForm()`. A language change recreates labels while preserving IDs,
working data, and the Advanced section.

### Build, translations, and Help integration

The `appearance_panel`, `appearance_settings`, `appearance_style` generator,
and `AppearanceDialog` models belong to the static `logger_ui` library shared
by the application and UI tests. They require no dependencies beyond existing
Qt. Translation-interface sources and headers are listed in
`qt_add_translations()`; the application and tests use the same
`:/i18n/contest_logger_pl.qm` catalog.

Panel and role names use persistent contexts `logger::AppearancePanel` and
`logger::AppearanceColorRole`; the dialog and diagnostics have their own contexts.
An `lupdate` audit confirmed 127 module texts with completed Polish translation
and preserved substitution markers. This does not imply full coverage of the
remaining historical text throughout the application.

The `resources/contests.qrc` resource embeds documents under `:/docs/`, including
the appearance plan, as well as the feature list and TODO under their root
paths. Help selects `USER_GUIDE.md` by filename, not by position in a sorted
list. `QTextBrowser::setSource()` with `MarkdownResource` preserves the
document address and correct resolution of relative references even after
changing documents. A missing guide has an explicit message. CMake installs
copies of documents in `share/doc/contest-logger/`; workstation preferences
are not resources or installation files.

## Module dependencies

The following diagram shows the main dependencies visible in C++ modules and
CMake targets. Not every module uses every Qt library element directly.

```mermaid
flowchart TB
    subgraph APPS["Programs"]
        APP["contest_logger"]
        SERVER_APP["contest_logger_server"]
    end

    subgraph PRESENTATION["Presentation layer"]
        UI["logger_ui<br/>main_window"]
        DIALOGS["Dialogs<br/>new_log, operator"]
    end

    subgraph CORE["logger_core"]
        subgraph DOMAIN["Contest domain"]
            TYPES["domain/types"]
            DEF_MODEL["domain/contest_definition"]
            DEF_LOADER["contest/contest_definition_loader"]
            ENGINE["contest/contest_engine"]
        end

        subgraph DATA["Data and files"]
            SQLITE["data/sqlite_repository"]
            APP_DATA["data/application_data"]
            CENTRAL["data/central_repository"]
            IMPORT["data/log_importer"]
            EXPORT["data/log_exporter"]
            SUPPORT_DATA["data/support_data_parser"]
        end

        subgraph SERVICES["Integration services"]
            RADIO["radio/radio_service"]
            BAND["radio/band_plan"]
            CW["cw/cw_keyer_service"]
            CLUSTER["cluster/dx_cluster_service"]
            CLIENT["network/sync_client"]
            SERVER["network/sync_server"]
            SECRET["network/secret_store"]
        end
    end

    subgraph DEPS["Libraries and stores"]
        QT["Qt 6<br/>Core, Widgets, Sql, Network, SerialPort"]
        YAML["yaml-cpp"]
        HAMLIB["Hamlib (optional)"]
        LOCAL_DB[("Local SQLite")]
        CENTRAL_DB[("Central SQLite")]
        YAML_FILES["Contest definitions<br/>YAML files"]
        SUPPORT_FILES["Support data<br/>CTY, call history"]
    end

    APP --> UI
    APP --> SQLITE
    UI --> DIALOGS
    UI --> ENGINE
    UI --> APP_DATA
    UI --> IMPORT
    UI --> RADIO
    UI --> CLUSTER
    UI --> CW
    UI --> CLIENT
    UI --> SECRET
    DIALOGS --> DEF_LOADER
    DIALOGS --> ENGINE
    DIALOGS --> APP_DATA

    DEF_LOADER --> DEF_MODEL
    DEF_LOADER --> TYPES
    ENGINE --> DEF_MODEL
    ENGINE --> TYPES
    ENGINE --> EXPORT

    SQLITE --> DEF_LOADER
    SQLITE --> EXPORT
    APP_DATA --> DEF_LOADER
    CENTRAL --> DEF_LOADER
    CENTRAL --> ENGINE
    IMPORT --> EXPORT
    IMPORT --> BAND
    EXPORT --> ENGINE
    SERVER_APP --> SERVER
    SERVER_APP --> CENTRAL
    SERVER --> CENTRAL
    SERVER --> DEF_LOADER
    CLIENT --> QT
    SECRET --> QT
    RADIO --> QT
    RADIO -. "if available" .-> HAMLIB
    CW --> QT
    CW -. "if available" .-> HAMLIB
    CLUSTER --> QT
    SQLITE --> LOCAL_DB
    CENTRAL --> CENTRAL_DB
    DEF_LOADER --> YAML
    APP_DATA --> YAML_FILES
    DEF_LOADER --> YAML_FILES
    SUPPORT_DATA --> SUPPORT_FILES
    UI --> QT
    DIALOGS --> QT
```

CMake library partition:

- `logger_core` contains the domain, data storage, definition loader, and
  integration services. It links Qt Core, Sql, Widgets, Network, and SerialPort,
  plus `yaml-cpp`. Hamlib support is added only if the library was enabled and
  detected.
- `logger_ui` contains the main window and Qt resources; it links `logger_core`.
- `contest_logger` links the application entry point to `logger_ui`.
- `contest_logger_server` links the server entry point to `logger_core`, without
  depending on the main window.

## Module responsibilities

| Module | Role |
|---|---|
| `domain` | Shared types and contest-definition model. |
| `contest_definition_loader` | Loads and validates YAML definitions. |
| `contest_engine` | QSO validation, duplicates, serial numbers, points, and multipliers. |
| `sqlite_repository` | Local log storage, schema migrations, and data backups. |
| `central_repository` | Canonical server data, synchronization events, and revisions. |
| `application_data` | Application data directories, settings, and built-in definitions. |
| `log_importer` / `log_exporter` | Import and validated ADIF/Cabrillo export. |
| `support_data_parser` | Imports call history, `master.cpy`, and `wl_cty.dat`. |
| `radio_service` / `band_plan` | CAT control, radio status, and band mapping. |
| `cw_keyer_service` | Transmission, message queue, and CW keyer providers. |
| `dx_cluster_service` | TCP/Telnet connection, reception, and spot storage. |
| `sync_client` / `sync_server` | Trusted-TCP synchronization client and server used by GUI and CLI. |
| `secret_store` | Secret storage retained for TLS/token paths in code; unused by the current GUI/CLI configuration. |
| `ui` | Main window, operator forms, and interaction with services. |

## Data flow

### Local log operation

1. `application_data` prepares the data directory, settings, and YAML definitions.
2. `contest_definition_loader` loads and validates the definition selected for the log.
3. The interface passes QSOs to `contest_engine`, which validates exchanges,
   detects duplicates, and calculates points and multipliers.
4. `sqlite_repository` saves QSOs and log state. Editing or importing revalidates
   and recalculates data.
5. `log_exporter` validates the final records and writes Cabrillo or ADIF.

After opening a log, the GUI builds the scoring state and callsign index from
chronological history. New QSOs appended at the end extend the state incrementally,
so ordinary logging does not require rescanning the entire history. Operations
that modify existing QSOs or ordering rebuild state from the log to preserve
correct scoring, duplicate handling, and multipliers.

### Central synchronization

The client retains a local database and persistent queue of operations to send.
After registering a station through trusted TCP without credentials, it sends
changes to the server, which saves them transactionally through
`central_repository`. The server is the canonical source of central state;
clients fetch subsequent revisions and update local state. Operations are retried
idempotently, and conflicts are passed to the operator for explicit resolution.
A serial number requiring a new reservation must be assigned by the server;
an acknowledged reservation may be used offline.

## Related documents

- [User guide](USER_GUIDE.md)
- [Contest definition format](CONTEST_DEFINITIONS.md)
- [Synchronization state and limitations](../NETWORKING.md) (Polish)
- [Building and release](BUILD_AND_RELEASE.md)
