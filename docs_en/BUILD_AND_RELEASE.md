# Building, Exporting, and Recovering Logs

## Exporting documentation to PDF

The `tools/build-docs-pdf.sh` script converts Markdown files from the `docs/`
directory using Pandoc and an available LaTeX engine:

```sh
sudo apt install pandoc texlive-xetex
bash tools/build-docs-pdf.sh
```

By default, it creates individual PDFs and one combined file,
`build/docs-pdf/documentation.pdf`. The output directory and combined-document
name can be changed with `--output-dir` and `--combined`; the full option list
is available with `bash tools/build-docs-pdf.sh --help`.

## Requirements and versions

- **Building:** CMake 3.21 or newer, a C++20 compiler, and a build tool such as
  Make or Ninja.
- **Qt:** 6.2 or newer, with Core, Widgets, Sql, Network, SerialPort, and
  LinguistTools; tests also require Test. Development files are required, as
  are compatible runtime libraries and Qt plugins, including QSQLITE and a GUI
  platform plugin.
- **SQLite:** the library used by the QSQLITE plugin must support UPSERT,
  available since SQLite 3.24.0. The complete minimum SQLite version has not
  been independently verified; CMake does not check it.
- **yaml-cpp:** development and runtime files are required; the project lists
  version 0.7 or newer, but CMake only requires the configuration package and
  does not check its version.
- **Hamlib:** optional for ordinary builds, needed for hardware CAT and CW
  through Hamlib. Version 4.6.3 or newer is recommended: older releases,
  including 4.5.5 and 4.6.2 without a distribution fix, have a use-after-free
  when changing locale. CMake does not check the version. The Linux and
  AppImage packaging scripts require Hamlib by default unless `--no-hamlib`
  is specified; the Windows packaging script requires Hamlib.

The minimum CMake and Qt versions are declared by the project configuration,
but configuration alone does not guarantee every dependency combination.
CI uses packages from Ubuntu 24.04, Debian 13, and Fedora 45; the Ubuntu
sanitizer job builds Hamlib 4.7.2, while the other jobs use system libraries.
This does not update the user's system library.

Ubuntu 24.04's Hamlib 4.5.5 package has this bug; check whether the provider
has backported a fix or install a newer version. Installing `libhamlib-dev`
from the system repository alone does not guarantee the recommended version.

For example, check tool and detected development package versions with:

```sh
cmake --version
c++ --version
pkg-config --modversion Qt6Core
pkg-config --modversion yaml-cpp
pkg-config --modversion hamlib
```

The `pkg-config` commands require the corresponding `.pc` files and report
packages in its search path, not necessarily those selected by CMake or loaded
at runtime. After configuration, check paths in `CMakeCache.txt`; Hamlib
headers and library must come from the same version.

## Building on Linux

Check for missing system packages before building:

```sh
bash tools/check-build-deps.sh
```

Use `--all` to also list every required package and its installation status:

```sh
bash tools/check-build-deps.sh --all
```

The script recognizes Debian, Ubuntu, Fedora and their derivatives, reads the
package database using `sudo` (or directly as root), and lists missing required
packages and optional Hamlib separately. It does not install or update anything.
Exit status 0 means all required packages are installed, 1 means some are
missing, and 2 means an error or unsupported distribution. It checks package
presence, not versions or libraries installed outside the package manager.

On Ubuntu, install dependencies and build the application:

```sh
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-serialport-dev qt6-tools-dev qt6-l10n-tools \
  libqt6sql6-sqlite libyaml-cpp-dev libhamlib-dev
cmake --preset release
cmake --build --preset release
cmake --install build/release --config Release --prefix package
```

The `release` preset does not build tests. To build a Debug configuration with
tests and run them:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug -C Debug --output-on-failure
```

Hamlib is optional. To explicitly build the application without it:

```sh
cmake -S . -B build-nohamlib -DLOGGER_ENABLE_HAMLIB=OFF
```

The CMake `package` target creates a `.tar.gz` archive containing the application
and example YAML contest definitions. Qt, SQLite, and yaml-cpp runtime libraries
must be installed through the system package manager.

Compiling the translation catalog uses the Qt LinguistTools component
(Linguist/lrelease). The application version shown in **Help > About Contest
Logger** comes from the `VERSION` field in the `project()` declaration in
`CMakeLists.txt`. The window also shows the build date and time and the author.

### Panel appearance and Help integration

Appearance modules are part of `logger_ui` and require no additional
dependencies. A normal build compiles the Polish catalog and embeds it in the
application and tests. Module sources and headers are included in translation
extraction. Existing Qt targets can be run with:

```sh
cmake --build --preset debug --target update_translations
cmake --build --preset debug --target release_translations
```

`update_translations` updates the TS catalog for the entire declared source
list, including earlier, untranslated application text. After running it,
review the changes; do not mark entries complete without translating them. For
the appearance module, 127 messages have been checked, including `%1`, `%2`,
and other placeholder consistency.

The user guide, appearance plan, and related feature/TODO lists are embedded
in application resources, so Help works without a source tree. CMake installation
also adds files to `share/doc/contest-logger/`, including
`docs/APPEARANCE_IMPLEMENTATION_PLAN.md`. It does not include user settings
under `ui/appearance/` or their logs.

Before release, a manual Windows/Linux matrix remains from the
[appearance acceptance plan](./APPEARANCE_IMPLEMENTATION_PLAN.md).
A successful build, test installation, and offscreen tests do not replace it.

Radio integration tests use Hamlib Dummy (model 1), including a local
`rigctld` process to test TCP transport (NET rigctl model 2). They require
Hamlib during building. The `rigctld` test is skipped if the tool is not in
`PATH`; both integration tests are skipped in a build without Hamlib.

## Linux installation packages

### Automated GitHub Actions release

Request a release by pushing a `release-request/X.Y.Z` tag pointing at the
current default-branch commit, for example:

```sh
git tag release-request/0.2.2
git push origin release-request/0.2.2
```

The version in the tag must be greater than the CMake version and every
existing `X.Y.Z` tag; the latest such tag must be an ancestor of the request.
The workflow prepares a new commit with that version and a `CHANGELOG.md`
entry, moving the `Unreleased` section and listing commits since the previous
tag. All tests and static analysis run against the prepared commit. After they
pass, separate x86-64 packages for Ubuntu 24.04, Debian 13, and Fedora 45 are
built and installation-tested.

Only after all stages succeed does the workflow push the prepared commit to the
default branch, create the `X.Y.Z` tag and publish a GitHub Release with the
packages and `RELEASE_NOTES.md`. The release description uses the same
changelog entry; GitHub also provides ZIP and tar.gz source archives for the
release tag. The request tag remains on the original commit.

Actions needs `contents: write`, and branch protection must permit GitHub
Actions to push. Publication stops if the default branch changes during the
run. Branch, tag, and release updates are not one transaction: after a
publication failure, check which items were created before completing the
release manually. The packages use the distribution's Hamlib; update that
library if it contains the bug described above.

### Local builds

Build the package for the target distribution and architecture. An Ubuntu DEB
package need not be compatible with Debian or another Ubuntu release, and an
RPM package should match the target Fedora release. The script does not perform
cross-compilation or bundle system libraries. Use a separate build directory
for each distribution.

```sh
# Debian / Ubuntu: installs compiler, CMake, Qt 6, yaml-cpp, Hamlib, and DEB tools.
bash tools/package-linux.sh --install-deps
sudo apt install ./packages/deb/contest-logger_*.deb

# Fedora: installs the appropriate build dependencies and RPM tools.
bash tools/package-linux.sh --install-deps
sudo dnf install ./packages/rpm/contest-logger-*.rpm

# Slackware: install the dependencies described below first.
bash tools/package-linux.sh
sudo upgradepkg --install-new ./packages/slackware/contest-logger-*.txz
```

If the output directory contains several versions, select one package filename.
APT and DNF obtain library dependencies from enabled repositories. Packages
also require the Qt SQLite plugin and GUI/platform plugins, which are loaded
dynamically and are not detected by ELF dependency scanners. The package
contains `contest_logger` and `contest_logger_server`, example contest
definitions, the application menu entry (KDE/GNOME), documentation, and the
license. It does not automatically start a service, create a system user, or
include user settings or logs.

Building runs with the current user's permissions. Only `--install-deps` uses
`sudo` (or runs the command directly if the process is root). Without it,
missing tools and libraries produce an error, and the script does not modify
the system. Hamlib is required by default so packaging does not silently omit
hardware CAT/CW support. Packaging scripts build a test-free Release
configuration; tests can be run separately in the Debug configuration described
above.
Linux and AppImage packaging also requires PortAudio, codec2 and libsamplerate
by default; the options below explicitly disable those features. Ordinary CMake
builds keep them optional. `LOGGER_REQUIRE_RTTY_AUDIO` and
`LOGGER_REQUIRE_RTTY_CODEC2` enforce their presence when enabled.
Building a DEB also requires the `file` utility, used by CPack to determine
library dependencies. The `--install-deps` option installs it.

Script options:

- `--format auto|deb|rpm|slackware` — automatic selection based on
  `/etc/os-release`; an explicit format must match the host distribution.
- `--no-hamlib` — intentionally omit Hamlib support and build dependencies.
- `--no-rtty-audio` — build without native RTTY audio.
- `--no-rtty-codec2` — build without the optional codec2 decoder.
- `--skip-tests` — retained for compatibility; tests are always skipped.
- `--build-dir PATH`, `--output-dir PATH` — paths relative to the current shell
  directory or absolute. Defaults are `build-package-<format>` and
  `packages/<format>`.
- `--jobs N` — positive number of parallel build jobs (default 2).
- `--maintainer 'Name <email>'` — DEB/RPM package contact; set it for release.
- `--help` — display help.

Slackware requires CMake >= 3.21, a C++20 compiler (`gcc-g++`), `make` (or
Ninja), Qt >= 6.2 (`qt6`, including development files, the QSQLITE plugin, and
platform plugins), yaml-cpp >= 0.7, Hamlib, PortAudio, codec2 and libsamplerate
development and runtime files (unless their features are disabled),
GNU tar, and xz. Install official packages from the matching Slackware release
through `slackpkg`; libraries unavailable in that release must be built with
their dependencies. Qt 5 bundled with Slackware 15.0 does not meet the Qt 6
requirement. `--no-hamlib` removes the Hamlib dependency.

The Slackware package contains `install/slack-desc` and an informational
`install/slack-required` list. The `installpkg` and `upgradepkg` commands do
not resolve dependencies from that list automatically; they must be installed
before Contest Logger. `--install-deps` intentionally stops on Slackware
instead of suggesting that dependencies can be resolved automatically.

## Building and packaging on Windows

The required tools are x64 C++ tools from Visual Studio 2022, Qt 6 for MSVC
2022 64-bit, CMake, and vcpkg. The Hamlib port in vcpkg does not support the
`x64-windows` MSVC triplet. Download a Windows Hamlib package containing
headers, the DLL library, and a `.def` file. The script creates an MSVC import
library from the `.def`, installs yaml-cpp and PortAudio through vcpkg, requires
Hamlib and PortAudio during
configuration, builds the application in a test-free Release configuration,
deploys Qt and runtime libraries, verifies the Hamlib and PortAudio DLLs, and
creates a ZIP archive. The optional codec2 decoder is built only when codec2
and libsamplerate are detected; the script does not install them. Windows
packaging still requires verification on the target platform:

```powershell
.\tools\package-windows.ps1 `
  -VcpkgRoot "$env:VCPKG_ROOT" `
  -HamlibRoot "C:\Hamlib" `
  -QtRoot "C:\Qt\6.8.0\msvc2022_64"
```

To build without Hamlib, set `LOGGER_ENABLE_HAMLIB=OFF` and
`LOGGER_REQUIRE_HAMLIB=OFF`. Use the above script for release packaging:
`LOGGER_REQUIRE_HAMLIB=ON` prevents accidental creation of a stripped-down build,
and package contents are checked for the Hamlib DLL. Before release, test the
package on the target Windows computer. A successful build does not confirm COM
port access or compatibility with the radio firmware.

## Configuring CAT through Hamlib

1. Install Hamlib development and runtime files and enable it with
   `-DLOGGER_ENABLE_HAMLIB=ON`. CMake detects Hamlib if the headers and library
   are in a standard search path. Otherwise, set `HAMLIB_INCLUDE_DIR` and
   `HAMLIB_LIBRARY`. Headers and library must come from the same Hamlib version;
   after changing installations, check these paths in `CMakeCache.txt` and
   reconfigure the project.
2. Find the numeric radio model ID in the Hamlib model catalog or documentation.
   Choose **Radio > Radio A/B CAT settings...**, enter the ID, and set the serial
   port and baud rate or the TCP endpoint `rigctld`.
3. On Linux, grant the operator access to the serial device (usually through
   the `dialout` group, followed by logging out and back in). On Windows, select
   the assigned `COM` port. Do not open the serial port in another application
   while the logger is using it.
4. To share the radio connection with another application or Hamlib CW provider,
   run `rigctld` and point other clients to its host and port instead of opening
   the same serial port twice. Restrict network listening to trusted/local
   clients.
5. Connect the radio and verify status and frequency before enabling SO2V/SO2R.
   The Mock backend allows testing without a transceiver. A successful build
   with Hamlib does not confirm hardware compatibility; test CAT, CW, and dual-
   receiver operation with the specific radio, firmware, and interface.

## Contest definitions

Contest definitions use YAML schema version 1. Import them with
**Contest > Import YAML definition...** or place examples in
`contests/examples/` before building. A definition specifies the contest
identifier and name, allowed bands and modes, sent and received exchange fields,
serial-number generation, QSO points, multipliers, and the duplicate key.
Field types are `rst`, `serial`, `integer`, `text`, `grid`, `callsign`, and
`enum`; multiplier types are `exchange`, `exchange_prefix`, `prefix`, `dxcc`,
and `country`. Exchange multipliers use a received field, and the prefix
multiplier derives the WPX prefix from the contacted station's callsign.
`exchange_prefix` takes the first alphabetic letter of the received value
(the value `NM` does not award a multiplier). DXCC and `country` multipliers
are resolved from the contacted callsign (`country` is an alias for a DXCC
entity from CTY). Multipliers can be counted separately by band and/or mode
with `per_band` and `per_mode`, conditioned with `when`, and exclude DXCC/
country values with `exclude`. `multiplier_band_weights` allows multipliers
to have different weights by band.

The loader rejects invalid YAML, unknown keys, duplicate fields, invalid regular
expressions, unsupported types, and values outside configured limits.
Conditional received-exchange fields and ordered `qso_point_rules` can use the
band, mode, received-exchange value, or CTY metadata. Sent-exchange fields can
also depend on the station location in CTY. Available location information
includes `dxcc`/`country`, `continent`, `cq_zone`, `itu_zone`, corresponding
`station.*` fields, `same_dxcc`, `same_country`, `same_continent`, and
`same_itu_zone` comparisons, and field presence through `has_received.<name>`.
The application resolves station and contacted-station locations after loading
a valid `wl_cty.dat` file; the file is required for geographic conditions and
DXCC/country multipliers. Without it, location-dependent conditions may not
match and CTY multiplier values may remain unresolved. `qso_point_rules` are
checked in order; the first matching rule determines QSO points, and if none
matches, `qso_points` is used. The condition syntax is described in
[CONTEST_DEFINITIONS.md](./CONTEST_DEFINITIONS.md). After changing rules, run
`ctest --test-dir build --output-on-failure`.

Included starter profiles cover CQ WW CW/SSB, CQ WPX CW/SSB, IARU HF, SP DX,
WAG, ARRL DX CW/SSB/10m, EU DX, and EU HF Championship. They are not certified
implementations of every organizer's rules; before the contest, verify the
profile conditions, scoring, and annual rule changes. Sent-exchange values for
a station are entered in the QSO form; they are remembered for the contest and
input context. Default RST values depend on mode (59 for phone, 599 for CW/
digital).

## Main-window layout

The operator form is in the center, and the contest log is docked below.
The DX bandmap, CW keyer, and contest summary are available as cards on the
right. The **Window** menu can show or hide panels or restore the default
layout. Window geometry and dock layout are saved through `QSettings`. Radio
CAT, DX Cluster, and CW keyer configuration are in the **Radio** menu, and
operator/station settings are under **Options**.

## Callsign support data and keyboard operation

**File > Import support data** accepts CSV/TXT call history, `master.cpy`, and
standard multi-line `wl_cty.dat`. The application validates files, saves their
paths in settings, and reloads them at startup. Call history suggests a call
and exchange. A prefix or exact CTY callsign match supplies country (DXCC
entity), continent, and CQ/ITU zones for suggestions, scoring conditions, and
DXCC/country multipliers. Without CTY data, location-dependent values cannot be
resolved.

A call-history header may begin with `CALL` or `CALLSIGN`; supported columns
include `NAME`, `QTH`, `STATE`, `GRID`, `SECTION`, `SERIAL`, `REPORT`, and
`EXCHANGE`. Headerless whitespace-separated rows use the format
`CALL NAME QTH EXCHANGE`. `master.cpy` contains one callsign per line,
optionally with additional columns. In the bandmap, **Up/Down** selects a spot
and **Enter** tunes the radio. Space moves through the callsign and received-
exchange fields, then returns to the callsign field.

## Validation and export formats

Select a contest and use **File > Export Cabrillo...** or
**File > Export ADIF...**. Before writing, the exporter validates the contest,
callsigns, UTC times, band/frequency, supported mode, duplicate keys, and
configured exchange fields. A validation error is shown to the operator and
does not replace an existing file. Export is written to a temporary file and
then committed atomously.

Cabrillo uses the version 3 record layout and maps common modes (for example,
USB/LSB/SSB to `PH`, RTTY to `RY`, and FT8/FT4/data to `DG`). If a QSO has no
CAT frequency, the band identifier is used. Before submitting the log, verify
contest-specific category headers and organizer requirements. ADIF contains
standard contact, time, band, mode, frequency, and sent/received-exchange
fields; frequency is omitted if it was not recorded. Older QSO entries containing
only exchange text are mapped to contest fields according to definition order;
the `field=value` format is also recognized. This allows validation and export
of the original exchange without a database migration.

## Local SQLite backups and recovery

The database uses the SQLite WAL journal, `synchronous=FULL`, a lock wait limit,
and a `quick_check` at startup. After an interruption, SQLite restores the valid
WAL. A corrupted database is not silently replaced; the application reports an
error.

**File > Back up database...** creates and verifies a consistent online
snapshot. The application also creates one verified automatic copy per day,
retaining the latest 30 copies in the Qt data directory under `backups/`.

To restore a copy, close Contest Logger and run:

```text
contest_logger --restore-backup <path-to-backup.sqlite>
```

The application verifies SQLite integrity and the logger schema before replacing
the database. The previous database (and WAL/SHM files) is retained beside the
restored copy with a `.before-restore-...sqlite` suffix. Restoration is blocked
if another logger instance is running. After the success message, restart the
application.

## Central synchronization server operation

The package includes `contest_logger_server`, but does not create a service or
system account. The server uses a separate `central-log.sqlite` file in
`--data-dir`; the GUI Host and CLI server may have different default data
directories. Do not use the application's local restore command for the server
database.

When the server is stopped, restore a verified central copy:

```sh
contest_logger_server --restore-backup <backup.sqlite> --data-dir <server-data-directory>
contest_logger_server --check --data-dir <server-data-directory>
```

The server preserves the previous database before installing a copy. Automatic
pre-migration copies do not replace the backup schedule. Installation, trusted
TCP/firewall, backup and recovery, update, and host-loss procedures are described
in [NETWORKING_OPERATIONS.md](./NETWORKING_OPERATIONS.md).

The current GUI/CLI does not configure tokens or certificates: connections use
unencrypted trusted TCP with no client authentication. Automatic Client/Host
startup is optional. `station_identity` carries computer name, station callsign,
and operator labels; the UUID is a protocol identifier but does not authenticate
the station in this mode. Descriptive values are declared by the client and must
not be treated as verified identity.

Before deployment, run the `ui_tests` and `sync_server_tests`. They cover the
connected-station table, description updates, older clients, invalid descriptions,
and synchronization flows. Read-only permission tests concern the retained
TLS/token variant, not current trusted TCP, in which every connected client has
read/write access. Automated tests do not replace failure testing and multi-
station pilot testing; details are described in [NETWORKING.md](../Siec.md) (Polish).

## Hardware test matrix

CI builds and tests the application on Linux and Windows, including Mock CAT,
the CW keyer, and a local DX Cluster TCP/Telnet test. It does not emulate a
physical serial port, radio firmware, Windows sleep/resume, or external PTT/
audio switching. Before field use, test every supported platform with the target
transceiver and USB/serial adapter, both directly through CAT and through
`rigctld`; also test cluster disconnect/reconnect and sleep/resume. Record the
radio model, firmware version, Hamlib version, transport, and hardware issue
results. Software SO2V routing binds every queued CW message to the selected
TX VFO. Hamlib receives explicit A/B selection, while cwdaemon rejects VFO B
because its protocol cannot select the TX VFO. This does not replace an RF
safety test with the target radio.

Maintain the following record for each supported radio/platform combination.
Do not mark a combination supported solely on the basis of Hamlib Dummy or
`rigctld`.

| Platform / version | Radio / firmware | CAT / Hamlib transport | Tuning and CAT mode | SO2V RX-focus/TX A/B | CW provider / VFO | Disconnect / reconnect | Sleep / resume | Result / evidence |
|---|---|---|---|---|---|---|---|---|
| To test | To test | To test | To test | To test | To test | To test | To test | To test |

For SO2V, separately verify that changing RX focus changes the radio TX VFO,
that a queued message remains assigned to the VFO selected when it was added,
and that abort/disconnect never redirects transmission to the other VFO. Record
actual RF/PTT observations and test configuration. Explicitly mark failures and
unsupported combinations; do not infer compatibility from a different model
using the same Hamlib backend.
