# Changelog

Notable changes are grouped by Git tag. The 0.2.0 entry summarizes the
functionality present at that tag; it is not a complete pre-0.2.0 history.

## [Unreleased]

- Dodano zapamiętywaną opcję w menu Window do włączania i wyłączania dokowania paneli.

## 0.3.0 - 2027-01-02

- fix release pipeline (712948f)
- Zmiana nazwy aplikacji na LnxLog, poprzednia byla mylaca (4d1f495)
- podniesiono wersje (589ca1f)

Linux packages use the distribution's Hamlib. Ubuntu 24.04 and Debian 13 may provide versions with a use-after-free; install Hamlib 4.6.3 or newer, or a distribution-patched version.

## 0.2.4 - 2027-01-01

- Integracja z GTTY. Logger controlkuje CAT, wysyla tekst do gtty ktore odpowiada za tx i rx rtty (66f015a)

Linux packages use the distribution's Hamlib. Ubuntu 24.04 and Debian 13 may provide versions with a use-after-free; install Hamlib 4.6.3 or newer, or a distribution-patched version.

## 0.2.3 - 2026-12-31

- porawka walidacji cty przy tworzeniu logu (88e293e)

Linux packages use the distribution's Hamlib. Ubuntu 24.04 and Debian 13 may provide versions with a use-after-free; install Hamlib 4.6.3 or newer, or a distribution-patched version.

## 0.2.2 - 2026-12-30

### Added

- Added an ARRL RTTY Roundup starter contest definition.
- Added a build-dependency checker for Debian, Ubuntu, and Fedora.
- Added GitHub Actions testing on Ubuntu 24.04, Debian 13, and Fedora 45,
  including UI tests, static analysis, and an Ubuntu ASan/UBSan build.
- Added a tag-request release workflow that prepares versioned changelog and
  release notes, tests the release commit, and builds Debian, Ubuntu, and
  Fedora packages.

### Changed

- Unified F1–F8 macros for CW and RTTY; in RTTY mode, messages are sent to
  the modified GTTY integration.
- Improved compatibility with Qt 6.2 and with Hamlib 4.7.2 and development
  versions.
- Updated English and Polish documentation for dependencies, packaging, and
  GTTY integration.
- Updated UI tests to match the current interface and improve asynchronous
  and rendering checks. Callsign suggestions are available in Check partial;
  the old keyboard selection in the Call field, blacklist editor, and
  aggregated spot-source details remain unavailable.

### Fixed

- Fixed CTY-dependent sent exchange validation when creating or editing a log.

### Known limitations

- The sanitizer job uses Hamlib 4.7.2 to avoid a use-after-free in older
  Hamlib releases. This does not update system installations; Hamlib 4.6.3
  or a distribution-patched version is recommended.
- Contest profiles are starter definitions and are not certified against
  every edition of the rules. Hardware and multi-station operation require
  further validation; see [TODO.md](TODO.md).

### Commits

- poprawka dla testu synchronizacji (c604ad3)
- poprawki do budowania paczek (6336af7)
- poprawki do checkout test (ecf538c)
- aktualizacja dokumentacji (334792a)
- dodano workflow do tagowania i release (30f0329)
- naprawa testow i aktualizacja dokumentacji (c5aaf52)
- poprawki testow - cz3 (3febd09)
- poprawki testow - cz2 (2d24225)
- poprawki testow (6500e1e)
- dodano testy dla debiana oraz fedora (d9f1bca)
- fix type error (6d8a980)
- add github actions (b08abfb)
- aktualizacja GTTY (aaedb94)
- Dodano kompatybilnosc wsteczna dla qt6.2 (c0d9c0f)
- poprawki dla hamlib wersji rozwojowej. zachowana kompatybilnosc dla 4.7.2 (95b00ce)
- update readme (166494f)
- Te same makra dzialaja dla CW i RTTY, w RTTY makra wysylane sa do GTTY (8eb8568)
- Dodano ARRL RTTY Roundup (cd7b245)
- Aktualizacja skryptu budujacego (2d12d6e)

Linux packages use the distribution's Hamlib. Ubuntu 24.04 and Debian 13 may provide versions with a use-after-free; install Hamlib 4.6.3 or newer, or a distribution-patched version.

## 0.2.1 - 2026-12-15

### Added

- Added optional OTRSP control over serial or TCP for SO2R TX/RX selection,
  band/mode synchronization, AUX mapping, and optional CW TX-radio checks.
- Added software CW coordination across networked stations, including
  band-lease contention handling and loss-of-connection safeguards.
- Added an integration with modified GTTY over XML-RPC for callsign and
  exchange entry and F1–F8 messages.
- Added an English documentation set, feature inventory, README, and PDF
  documentation build tool.

### Limitations

- OTRSP and CW coordination require verification with the actual station.
  Software coordination does not replace a hardware interlock.
- The GTTY integration does not provide an MMTTY integration.

## 0.2.0 - 2026-12-03

The following highlights describe the functionality present at this tag.

- SQLite log files with QSO validation, duplicate checks, editing, search,
  backups, recovery, and incremental scoring.
- YAML contest profiles, conditional scoring and multipliers, CTY/SCP and
  call-history data, and ADIF/Cabrillo export.
- Hamlib and Mock CAT backends, SO2V and basic SO2R operation, and
  Hamlib, cwdaemon, and Mock CW keyers.
- DX Cluster connections, bandmap filtering and navigation, rate views, and
  optional online scoreboard reporting.
- A customizable operator interface with independent panel appearance,
  Polish/English language selection, and embedded help.
- Trusted-network log synchronization with persistent queues, conflict
  handling, serial-number reservations, and station status.

Network synchronization uses trusted TCP without client authentication or
encryption; it is intended only for a trusted LAN/VPN. Contest definitions
and equipment-dependent functions still require independent validation.
