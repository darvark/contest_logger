# Program Features

An inventory of features available in the current version of Contest Logger.
Features requiring a physical radio or external controller are not considered
hardware-verified here. Limitations and remaining work are collected in
[TODO.md](TODO.md).

## Logging and Contests

- YAML contest definitions with schema, exchange-field, range, pattern, and rule validation.
- Each log is a separate SQLite file containing QSOs, contest definitions, station and exchange settings, CW/ESM macros, and copies of the SCP, CTY, and call-history data used. **File → New log...** asks for the file name and location after contest selection; **File → Open log...** (`Ctrl+O`) selects a file from disk. The log name matches the file name, without an automatically appended date.
- QSO logging with callsign validation, dupe checking, serial numbering recovered from saved values, and QSO editing. A dupe may optionally be saved; it has 0 points and grants no multiplier.
- After loading a log, the score state and call sign index are built from saved QSOs. A new chronologically latest QSO extends this state incrementally instead of recalculating the entire history; edits and changes requiring order restoration rebuild it. The table displays up to the latest 1000 matching records.
- Marking QSOs invalid and restoring them from the context menu. The record remains in history and synchronization; an invalid QSO does not affect scoring, multipliers, or export.
- Callsign suggestions from Super Check Partial, call history, and logged QSOs appear in Check partial. Clicking a suggestion inserts it; typing does not automatically replace the field text.
- Band-and-mode rate summary and a chart of QSO counts in five-minute intervals over the last hour.
- The **Needed QSO / Mult** view counts current, distinct spots that can be logged and new multipliers per band/mode; selecting a row sets the bandmap filters.
- The bandmap provides band/mode/continent filters and new-multiplier filtering, hiding of worked stations, keyboard navigation, call/band/mode deduplication, and navigation to the next unworked multiplier. Station/spotter blacklisting uses a saved setting but currently has no editor in the interface.
- The **Check callsign** window shows a band × mode matrix for the entered call; `+M` denotes a recognized new multiplier, while `M` denotes one already worked. Values dependent on an unknown exchange or missing support data remain unrecognized.
- Automatic database backups with configurable interval and retention, plus explicit rollback of YAML definition versions and downloaded support data.
- The **Operating → Allow logging duplicate QSOs** setting is disabled by default; enabling it permits saving and editing dupes without assigning points or new multipliers.
- Editing UTC time, callsign, frequency, band, mode, and sent/received exchange; rules are rechecked and values recalculated after editing.
- Log search by call or exchange and filtering by band, mode, and QSO validity; the default chronological order remains unchanged, and the table shows up to the latest 1000 matching records.
- Preservation of exchanges in structured SQLite fields, migration of older entries, and fallback for historical text data.
- Conditional scoring through `qso_point_rules` and field requirements through `required_when`.
- Band-dependent multiplier weighting through `multiplier_band_weights` (e.g. WAE profiles).
- The **Summary** view shows a separate column for each contest-definition multiplier when several exist (e.g. CQ Zone and DXCC in CQ WW); the division also covers totals, the top score bar, and Rate summaries. It does not change scoring rules.
- `exchange`, `exchange_prefix`, `prefix`, `dxcc`, and `country` multipliers; `when` conditions a multiplier on band, mode, exchange, or CTY metadata, and `exclude` excludes DXCC/country entities. CTY data from `wl_cty.dat` supplies country, DXCC, continent, and zones for scoring rules and conditions. Multiplier state is reconstructed from the log and presented in the table and summary.
- Starter contest definitions including CQ WW, CQ WPX, IARU HF, SP DX, WAG, ARRL DX, ARRL Sweepstakes CW/Phone, EU DX, and EU HF Championship. These are starter profiles, not certification of compliance with every rule edition.

## Radio and Forms

- CAT through Hamlib (serial radio or rigctld/TCP) and a Mock backend for operation and testing without hardware.
- Contest profiles may define RTTY mode, but the application has no RTTY decoder/modulator or MMTTY integration.
- Hamlib configuration validation, a one-time connection test, save/connect/disconnect, automatic connection at startup, and CAT-state monitoring.
- Frequency synchronization with the form band; a mode change from the radio does not overwrite a manual selection unless the radio mode itself changes. A stale CAT reading is reported.
- SO2V: two QSO contexts for VFO A/B, independent frequencies, and RX-focus selection. Dual-RX availability is reported separately from dual-VFO.
- Basic SO2R: two independent CAT controllers, two QSO contexts assigned to separate radios, active-radio selection, spot routing, and explicit CW-radio selection.
- Optional OTRSP SO2R controller over serial or TCP: TX/RX selection, band and mode synchronization, band-to-AUX-output mapping, and optional verification of the TX radio before CW transmission. It requires checking with the specific device; it does not provide direct PTT, audio, or rotator control.
- CW routing in SO2V associates messages with the target VFO: Hamlib receives explicit A/B, and cwdaemon blocks transmission on VFO B. This does not confirm the actual RF/PTT path on a specific radio.

## CW and Operator Handling

- Hamlib, cwdaemon/UDP, and Mock keyers; message queue, WPM setting, and queue interruption/cancellation.
- Integration with modified GTTY through XML-RPC: double-clicking callsigns and subsequent exchange fields, plus F1–F8 macros. Classification, RST, and TX limitations are described in the [user guide](docs_en/USER_GUIDE.md#gtty--rtty). MMTTY Engine integration is not implemented.
- End-of-transmission confirmation by cwdaemon, Mock, and Hamlib through nonblocking PTT reads for backends with generic `wait_morse`. Custom Hamlib callbacks use estimated time.
- Run and Search & Pounce, mode memory, and switching to S&P when frequency changes in Run.
- CW ESM with separate editable message sequences for Enter in the Call field and successful QSO save; configuration is stored per contest. Default contents correspond to F5 and F3.
- Auto CQ repeats F1 in Run/CW mode and stops on actions including entering a callsign, changing mode, interruption, or keyer loss.
- Editable F1–F8 messages; macros include callsign, own call sign, operator, WPM, serial/NR, sent exchange, and exchange fields.
- Spot navigation by keyboard, tuning the active radio, and copying the call sign into the form.

## DX Cluster and Support Data

- Multiple parallel TCP/Telnet connections to clusters and compatible local skimmers, with reconnect and a time parser accounting for midnight rollover. Configurations are retained, and each spot's source is visible in the bandmap and announcements.
- Bandmap with band, mode, continent, and new-multiplier filters, sorting, hiding worked QSOs, spot selection and tuning of the selected radio. Repeated call/band occurrences are aggregated in the bandmap to the latest spot; the announcements panel retains entries from every source.
- Spots are stored in SQLite and automatically deleted after 24 hours, with no limit on the number of current records.
- CSV/TXT call-history import, `master.cpy`, and `wl_cty.dat`; data validation, path retention, partial-call checking, exchange suggestions, and CTY lookup.

## Export, Backups, and Interface

- ADIF and Cabrillo log export with validation before atomic save.
- Optional CQ WW and CQ WPX result publication to Contest Online ScoreBoard through HTTPS, with sending disabled by default, status, and retry; the password is stored in the system secret store.
- SQLite backups, integrity checking, and recovery of a verified copy.
- Local audit of QSO creation, editing, invalidation, and deletion. **Operating → Undo last QSO change** restores the previous state as a new version and an outbox entry; limitations are described in the [user guide](docs_en/USER_GUIDE.md).
- Operator layout with QSO forms, log table, and bandmap, CW, and contest-information panels; panels can be managed from the menu, and their layout is retained.
- Two input panels for SO2V/SO2R, keyboard support, and dupe/mult indicators.
- **Options → Window appearance...** and the context menu open a shared editor for 16 panels, independently for A/B. Colors (including alpha), 8–32 pt fonts, and Advanced roles have live preview, Apply/OK/Cancel, and reset of role/panel/all. Preferences are local in QSettings and do not change QSO data or docking, and remain after data refresh or contest change. Changing the log file also preserves the working preview of an open editor; preferences do not enter the log file. Geometry accounts for fonts, large panels/forms/CW can scroll, bandmap axis labels use a shared layout with hit-testing, and the Rate label does not overlap the bars. Changes preserve focus, field data, selection, and scrolling, without recalculating points. A save error does not close the editor. 8/32 pt fonts, 100/150/200% scaling, A/B independence in SO1R/SO2V/SO2R and CQ WW/IARU have offscreen tests; manual review remains on Windows/Linux. Details: [user guide](docs_en/USER_GUIDE.md#individual-panel-appearance--deployment-status).
- Separate semantic-color roles preserve DUPE/NEW MULT markings, invalid-QSO strikethrough, and worked-spot italics. Selection has its own colors, including when unfocused. For changed ordinary-text pairs, the application warns about contrast below 4.5:1, accounting for alpha; the warning does not block apply or save.
- English/Polish language selection retained in settings; catalog-covered labels update immediately, without restart or window reconstruction. Untranslated text remains in English.
- **Help → User manual** opens the embedded guide, independently of the order of the seven documents in the list. The appearance plan, feature list, and TODO are available offline, and links among them work without the source tree. The appearance-module own text has complete Polish translations; manual review of native dialogs remains separate verification.

## Network Synchronization and Station Status

- Local operation is the default; **Options → Network operation...** allows selecting server/client role and station name. The GUI server exposes only the currently open log, using its SQLite database, without a separate central log. Changing the open log stops network operation. The separate headless server `contest_logger_server` remains a legacy tool.
- The current GUI Client/Host and CLI server connection uses trusted TCP without TLS or client authentication. Every reachable station has read and write access; security depends solely on a trusted LAN/VPN and firewall. Do not expose the server to the Internet.
- The code retains an internal TLS/token path, secret store, and `read`/`write`/`admin` roles, but they are not available in the current GUI or CLI configuration and do not describe the current deployment mode.
- Persistent outbox, idempotent replay, incremental synchronization, snapshot, event retention, push notifications, and polling fallback.
- The client must have a log open with an identical YAML definition (SHA-256); the local UUID is automatically linked to the server log UUID, without creating a new log. Existing local QSOs remain preserved and enter the send queue.
- The server rejects a second station with the same name (including the server name), ignoring case and leading/trailing spaces; repeated UUID control is also retained.
- QSO conflict resolution: server acceptance, reapply the local change, or manual field merge with persistent audit. Server roles and read-only clients apply only to the legacy TLS/token path, not to current trusted TCP.
- Central serial-number reservations, local cache, and persistent request queue; new numbers require the server, and a confirmed reservation remains usable offline. Administrative operations from the TLS/token variant are unavailable in current trusted TCP.
- CW coordination: the server atomically assigns a reported band to one session, and denial identifies the blocking station. Approval is renewed while a queue runs; lack of acknowledgment prevents starting the next message. On connection loss, the current message may finish, pending messages are canceled, and the lease expires. After server restart, new approvals are suspended for 10 seconds. The mechanism does not control manual PTT or other applications and does not replace a hardware interlock; current versions are required on all stations.
- **Options → Network status and queue...** shows connection state, revisions, last contact, outbox, conflicts and reservations, and a list of actively connected stations for the selected log.
- The station list shows computer name, station call sign, operator, and state, with the own station highlighted. Refresh every 5 seconds and manually; operator change without reconnecting. UUIDs remain protocol identifiers, not table columns. Missing descriptions on older clients/servers are shown as **Not provided**.
- Server diagnostic metrics (endpoint requiring an administrator role in the legacy TLS/token variant), client state, lag, outbox counters, and transaction times; the diagnostic export can include metrics if available.
- Backup before central-database migration and server-side `--restore-backup`; the [operations procedure](docs_en/NETWORKING_OPERATIONS.md) describes installation, trusted TCP/firewall limitations, backup/restore, updates, and host loss.

Network synchronization is not yet confirmed for contest operation. Remaining
full failure scenarios, restore testing in the target environment, and
multi-station piloting are listed; operational details are in the
[synchronization server operations guide](docs_en/NETWORKING_OPERATIONS.md).
The detailed implementation status and TODO list are currently available in
Polish: [Siec.md](Siec.md) and [TODO.md](TODO.md).

## Test-Confirmed Scope

- Qt tests cover logging and editing QSOs through the UI, validation, duplicates, and table refresh.
- CAT can be tested without a radio through Mock, Hamlib Dummy, and local `rigctld`; DX Cluster tests use a local Telnet simulator.
- Synchronization tests cover three independent client databases, conflicts, restart/retry, reservations, and central backup/restore. UI and protocol tests cover station list, computer/operator descriptions, operator changes, disconnection, read-only client, and older client without descriptions. CW coordination tests cover band contention, denial with station name, disconnection expiry, server restart, and queue cancellation after loss of approval.
- CI builds and tests the project on Linux and Windows. Software tests do not replace testing with physical radios, serial ports, or audio/PTT controllers.
