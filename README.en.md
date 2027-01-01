# Contest Logger

Cross-platform contest logger for shortwave ham radio on Linux and Windows,
written in C++20 and Qt 6. It supports local SQLite logs, YAML contest
definitions, exchange validation, duplicate checking, scoring and multipliers,
keyboard QSO entry, CAT radio connectivity, optional SO2R control through OTRSP,
and optional synchronization of the currently open log across a LAN with plain
TCP.
RTTY integration uses [GTTY ](https://github.com/gjyoung1974/GTTY); see the [user guide](docs_en/USER_GUIDE.md#gtty--rtty) for setup and
the required interfaces.
Experimental native RTTY receive is available via **Radio → Enable native
RTTY RX** and **Native RTTY RX settings...**, including audio input selection.
Native TX is not implemented; enabling RX does not disable configured GTTY
transmission.
During normal chronological entry of new QSOs, the score and visible log table
are updated incrementally; edits and operations requiring recalculation refresh
the log state.

![Contest logger](contest_logger.png)

**[User guide (incomplete English draft)](docs_en/USER_GUIDE.md)** contains
screenshots, configuration instructions, keyboard shortcuts, and known
limitations. For reliable instructions, use the
[Polish user guide](docs/Instrukcja_obslugi.md). **[Application
architecture](docs_en/ARCHITECTURE.md)** describes the modules and their
dependencies. An overview of implemented features is available in
[FEATURES.md](FEATURES.md).

## Requirements

- CMake 3.21 or newer, a C++20 compiler, and a build tool.
- Qt 6.2 or newer: Core, Widgets, Sql, Network, SerialPort, LinguistTools,
  and Test (Test is required only to build the tests).
- The SQLite Qt driver plugin (`QSQLITE`); its SQLite library must support
  UPSERT (SQLite 3.24.0 or newer).
- yaml-cpp 0.7 or newer; CMake does not check the version number.
- Hamlib for hardware CAT and CW support is optional; version 4.6.3 or newer
  is recommended. Without it, the Hamlib backend is unavailable.
- PortAudio is optional and required for native RTTY receive. Disable it with
  `-DLOGGER_ENABLE_RTTY_AUDIO=OFF`.
- The optional codec2 RTTY decoder requires codec2 and libsamplerate; disable
  it with `-DLOGGER_ENABLE_RTTY_CODEC2=OFF`.

See the [build guide](docs_en/BUILD_AND_RELEASE.md#requirements-and-versions)
for details, including older Hamlib limitations and dependency checks.

## Building and Testing

Release build without tests:

```sh
cmake --preset release
cmake --build --preset release
```

Debug build with tests:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug -C Debug --output-on-failure
```

GitHub Actions builds and runs the tests, including UI tests, on Ubuntu 24.04,
Debian 13 and Fedora 45. The Ubuntu AddressSanitizer/UndefinedBehaviorSanitizer
job uses Hamlib 4.7.2; the other jobs use system libraries. CI also checks C++
with Cppcheck and shell script syntax. Leak detection is disabled in the
sanitizer job because the Qt offscreen platform may retain allocations at exit.

On first launch, the application creates the data directory determined by
Qt. It contains the configuration
`config/ContestLogger/ContestLogger.ini` (handled by `QSettings`) and a
`contests/` directory with copies of the built-in YAML definitions. The default
directory is `~/.local/share/ContestLogger/` on Linux and
`%APPDATA%\ContestLogger\` on Windows. Existing settings are copied one time
into the INI file, without deleting the original. Missing built-in definitions
are recreated at startup; existing files are not overwritten.

Each log is a separate SQLite file in a location selected by the user.
**File → New log…** opens the save-file dialog after contest selection, and
**File → Open log…** (`Ctrl+O`) selects a file from disk. The log name
matches the file name without the `.lcl` extension; the date is not appended
automatically. Existing `.sqlite` logs can still be opened.
The file contains QSOs, YAML definitions, station data, exchanges, CW/ESM
macros, and copies of the SCP, call-history, and CTY lists used. It does not
require the original support files.
CAT ports, device configuration, network settings, and window appearance remain
local.
Before moving the file, close the log/application or make a copy through
**Back up database…** (SQLite WAL). The former shared
`contest-logger.sqlite` database remains untouched; it is not converted
automatically. Logs from older versions can be exported to ADIF/Cabrillo and
imported into new files.

If Hamlib is installed in a non-standard directory, specify
`HAMLIB_INCLUDE_DIR` and `HAMLIB_LIBRARY` while configuring CMake. Detailed
Linux and Windows build and packaging instructions are available in
[docs_en/BUILD_AND_RELEASE.md](docs_en/BUILD_AND_RELEASE.md).

## YAML Contest Definitions

Definitions use schema version 1. Unknown keys, invalid YAML, invalid regular
expressions, duplicate fields, and unsupported exchange or multiplier types are
rejected with a message identifying the source of the error.

```yaml
schema_version: 1
id: serial-sprint
name: Serial Sprint
description: CW contest with an automatically transmitted serial number.

bands: [80m, 40m, 20m]
modes: [CW]

exchange:
  sent:
    - name: report
      label: Signal Report
      type: rst
      default: "599"
    - name: serial
      label: Serial Number
      type: serial
      generated: true
      width: 3
  received:
    - name: report
      type: rst
    - name: serial
      type: integer
      min: 1
      max: 9999

scoring:
  qso_points: 2
  serial_start: 1
  multipliers:
    - type: prefix
      per_band: false

dupe_key: [callsign, band, mode]
```

Exchange field types are `rst`, `serial`, `integer`, `text`, `grid`, `callsign`,
and `enum`. Fields can specify, among others, `required`, `generated`,
`default`, `pattern`, `width`, `min`, and `max`. Multipliers can be based on an
exchange field, WPX prefix, or CTY data: `exchange`, `exchange_prefix`, `prefix`,
`dxcc`, and `country`. DXCC/country multipliers require a loaded
`wl_cty.dat` file; CTY zones and continent may be used in rule conditions.
Scoring can use conditional rules and per-band multiplier weights
(`multiplier_band_weights`). Serial numbering starts at the greater of
`serial_start` or the highest number already stored in the log.

Included definitions are starting profiles, not certified implementations of
the full rules. Check the scoring, conditions, and current organizer rules
before use. A complete syntax description is available in
[docs_en/CONTEST_DEFINITIONS.md](docs_en/CONTEST_DEFINITIONS.md).

## Support Data

The **File > Support data** menu loads call-history data from CSV/TXT,
`master.cpy`, and standard `wl_cty.dat`. Files are validated, their paths are
saved in the configuration, and the data is reloaded at startup. Call history
supplies exchange suggestions, and CTY data supplies country, DXCC, continent,
and CQ/ITU zones.

## Features and Limitations

- QSO logging and editing, exchange validation, duplicates, serial numbers,
  scoring, and multipliers.
- Incremental append of the newest QSO to the scoring state and visible table;
  full refresh remains available for changes requiring recalculation.
- CAT through Hamlib or the Mock backend, SO2V/SO2R modes within the scope
  described in the guide, optional OTRSP controller (serial/TCP) for TX/RX
  routing, bands, modes and AUX, Hamlib/cwdaemon/Mock CW keyer, and DX Cluster
  client.
- Independent appearance of 16 panels: colors, 8–32 pt fonts, preview, save,
  and reset in **Options → Window appearance...**, separately for A/B.
  Preferences remain local. The [guide](docs_en/USER_GUIDE.md#individual-panel-appearance--deployment-status)
  describes operation, and the [acceptance plan](docs_en/APPEARANCE_IMPLEMENTATION_PLAN.md)
  lists remaining manual Windows/Linux verification.
- Cabrillo 3.0 and ADIF export, SQLite backups, and log import.
- **Options → Network operation...**: choose server/client role and a unique
  station name. The server writes client QSOs directly into the open log,
  without creating a separate central log. Clients must open a log with the
  same contest definition; its name and local UUID may differ.
  QSOs and changes synchronize automatically, and the station panel shows the
  server and clients. Connections use TCP without TLS or authentication.
  Every station has its own SQLite database; do not share a database file over
  the network.
- In network operation, logger-generated CW transmission requires server
  approval for the band; denial identifies the blocking station. If the
  connection is lost, the current message may finish, but the queue is canceled.
  This is software coordination, not a hardware interlock: manual PTT, other
  applications, and older clients can bypass it. Details and limitations:
  [CW transmission coordination](docs_en/USER_GUIDE.md#cw-transmission-coordination).

Trusted TCP does not encrypt traffic or authenticate clients. Every station
that can connect to the server receives read/write access; trust in the
LAN/VPN and firewall restrictions are the only access boundary.
Do not expose the server port to the Internet. Network synchronization has not
been approved for contest use. Full failure testing, restore testing in the
target environment, and multi-station piloting are required before deployment.
Details are described in
[the synchronization server operations guide](docs_en/NETWORKING_OPERATIONS.md).
The [networking implementation status](Siec.md) is currently available
in Polish.

## Documentation

- [User guide (incomplete English draft)](docs_en/USER_GUIDE.md) — configuration,
  log operation, radio, CW, DX Cluster, export, and backups. The complete guide
  is available in [Polish](docs/Instrukcja_obslugi.md).
- [Application architecture](docs_en/ARCHITECTURE.md) — architecture diagrams
  and module dependencies.
- [Building and releasing](docs_en/BUILD_AND_RELEASE.md) — compilation,
  packages, Hamlib, export, data recovery, and hardware testing.
- [Contest definitions](docs_en/CONTEST_DEFINITIONS.md) — YAML syntax.
- [Contest-rule audit](docs_en/CONTEST_RULE_AUDIT.md) — profile scope,
  confirmed rules, and remaining limitations.
- [Networking implementation status](Siec.md) (Polish) — current network
  mode, security limitations, and implementation status.
- [Synchronization server operations](docs_en/NETWORKING_OPERATIONS.md) —
  trusted TCP, network/firewall limitations, server backup and recovery.
- [Program features](FEATURES.md) — an inventory of implemented
  capabilities.
