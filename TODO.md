# TODO — further development

Completed features are listed in [FUNKCJONALNOSCI.md](FUNKCJONALNOSCI.md). This list includes only further work and known limitations.

Priorities:

- **P1** — data correctness or behavior required for safe operation.
- **P2** — significant improvements before wider use.
- **P3** — further logger development.

Tasks are divided according to hardware dependencies: the software section covers work that can be implemented and tested without a radio connected, while the hardware section requires a device, controller, or validation at a real station. Some tasks in the latter section also have a software stage.

## Software and network changes

### P1 — data correctness and consistency

- [ ] **Verify remaining CI errors unrelated to the UI.** In one earlier Ubuntu run, the synchronization test exceeded the 5-second wait limit. An ASan heap-use-after-free error in `setlocale` was reproduced with Hamlib 4.6.2; the sanitizer job now uses Hamlib 4.7.2, which contains the fix. Older system libraries still need updating. Confirm the results in the next CI run.
- [ ] **Verify contest definitions against current rules.** The profile and source audit found and fixed the IARU HF, EUDX, and WAG scoring rules; reference cases and support for the DOK multiplier based on the first letter were added (including special DOK values beginning with digits and excluding NM). Role-specific ARRL DX profiles were added for W/VE entrants (state/province, power, and DXCC per band); the existing profiles remain for DX entrants. ARRL 10m now has exchange classes and multipliers dependent on the station class, an ARRL RTTY Roundup profile was added, EUDX limits regions to FR20/NL13, and IARU requires exactly one received exchange variant. Tests check the Cabrillo QSO row for all 24 YAML files and the duplicate key. This is not full certification: DXCC/EUDX country validation, IARU category restrictions, independent cases for every scoring/multiplier branch, full eligibility and WAE export, and organizer confirmation of exports remain outstanding. Detailed status and sources: [contest-definition validation audit](docs_pl/Walidacja_definicji_zawodow.md). Sources: [ARRL IARU HF](https://contests.arrl.org/ContestRules/IARU-HF-Rules.pdf), [EUDX](https://www.eudx-contest.com/rules/), [DARC WAG 2026](https://www.darc.de/der-club/referate/conteste/wag-contest/en/rules/).
- [ ] **Extend the contest rules engine only for verified cases.** Added own and received ITU zone comparison, exchange-field presence, multiplier from the first letter of the received exchange, and an exclusion list for DXCC/country multipliers. These are used in IARU/EUDX/WAG, in the W/VE role-specific ARRL DX profiles, and in the station-class-dependent ARRL 10m profiles. Do not add further exceptions or band/category change restrictions without specific rule cases, definition validation, and preservation of existing logs.

### P2 — network synchronization and operations

- [ ] **Restore the missing spot interface and hint elements.** The blacklist editor and aggregated spot source details are unavailable in the current band map; call-sign suggestions are now only in the Check Partial panel, without the previous keyboard selection in the Call field.
- [ ] **Extend and verify TX coordination.** The current lease covers CW transmitted by the logger, a single band reservation on the server, and a 10-second expiry; it does not cover manual PTT, legacy clients, or external applications. Evaluate priority rules and the scope of blocked stations, plus failure scenarios, long TX, restart, and network partition, before wider use. Do not treat the mechanism as a hardware interlock.
- [ ] **Provide an authenticated synchronization mode in the GUI and CLI server.** Current trusted TCP neither encrypts traffic nor authenticates clients; roles and the TLS/token path exist only as an unavailable legacy variant. Assess whether this path can be completed securely, configure it in both applications, and test read/write/admin roles, rejection of untrusted clients, and configuration migration. Until it is implemented, do not present trusted TCP as secure outside a trusted LAN/VPN.
- [ ] **Expand synchronization failure tests.** Trusted mode has tests for server restart with a persistent outbox, operation replay, cursor/QSO consistency across three clients, reconnect after unavailability, loss of response after commit, and batch rejection followed by retry. Reproduction of disconnections at subsequent protocol stages and during restart with an active transfer/snapshot remains.
- [ ] **Measure synchronization queue performance.** The local GUI incrementally updates the score state and table for the newest QSO in chronological order; measuring this path with approximately 2,000-QSO logs does not replace a baseline for network synchronization. The integration test records a local measurement for two operations in one request (approximately 52 ms in the current run). Collect timing and request/error counts for queue sizes 1/8/16 and controlled network delays, compare with individual sending, and measure the latency of one QSO.
- [ ] **Add a periodic, non-blocking consistency audit.** A manual audit is available. Automatic execution remains deferred until the cost on larger logs is measured and behavior in a pilot is verified; after that, the interval and idle condition can be established.
- [ ] **Measure server connection-limit scaling.** The test covers the limit of two simultaneous clients, rejection of excess connections, and release of capacity after disconnection. It remains necessary to measure a growing number of clients and simultaneous synchronizations, stability, write time, memory usage, and SQLite behavior at the target scale.
- [ ] **Pilot performance and scale changes.** On a target LAN/VPN, test a long queue, batching, consistency audit, several simultaneous clients, network loss, and host restart. Confirm QSO consistency, absence of operation loss, and measurement results before increasing the limit or declaring the changes contest-ready.

### P3 — development

- [ ] **Complete acceptance of independent window appearance.** Stages I-VI, VIII, and the automatic portion of stage VII are complete: 16 panels, local preferences, semantic colors, contrast, and a shared editor in Options and the context menu. Tests cover A/B independence in SO1R/SO2V/SO2R, file changes with the editor open, restart, resets, 8/32 pt fonts, CQ WW/IARU, and approximately 2,000 QSOs, without resetting the model or SQLite saves during preview. Dynamic IARU header widths and the docking reset crash at large font sizes were fixed. Appearance set: 60 successful results at 100/150/200% scale, plus 60 with AddressSanitizer (without leak checking). Full UI in stage VII: 138 successful results and six known earlier failures. CMake integration, all 127 Polish module strings, documentation, and offline help are complete. Manual Windows/Linux acceptance remains (including real DPI, monitor changes, native dialogs, and SO1R/SO2V/SO2R layouts). Stage VII is not fully closed. Default colors and fonts remain unchanged: [implementation plan and acceptance matrix](docs_pl/Plan_implementacji.md).
- [ ] **Develop digital-mode reception after validating MMTTY integration.** Evaluate a portable decoder interface (for example, FLdigi) and multiple RX windows, dupe/multiplier highlighting, call-sign and exchange capture by click, and a received-character queue. Capture must populate the form without independently submitting a QSO; preserve operation without a decoder and test platform integrations separately.
- [ ] **Develop GTTY integration.** Agree on the event interface with the GTTY project, add support for transmitted exchange and received RST, and implement safe TX coordination for network/SO2R operation. The current integration is described in the [manual](docs_pl/Instrukcja_obslugi.md#gtty--rtty).
- [ ] **Complete the contest profile library according to verified demand.** Identify missing, frequently used contests, prioritize them based on operator needs, and add profiles only after verifying current rules, exchanges, scoring, multipliers, and export.
- [ ] **Complete the Polish translation catalog.** Translate the remaining messages, dialogs, and hints, and add catalog coverage validation; untranslated text currently remains in English.
- [ ] **Pilot multi-station synchronization.** Test two and three stations in sequence, measure latency and resource usage, verify network loss and host restart, and establish release criteria and a controlled rollout before wider deployment.

## Changes requiring hardware or on-station validation

### P2 — operator support and reliability

- [ ] **Test CW coordination on a real multi-transmitter station.** Verify keyer behavior, real-time TX completion, loss of connectivity, and server restart with an RF path that is disconnected or protected. Evaluate an independent hardware interlock; software tests do not guarantee that the transmitter will be switched off.
- [ ] **Verify CW confirmation through Hamlib on hardware.** Software tests cover Dummy fallback and abort/disconnect. Check PTT polling, abort, and disconnect on models using the generic `wait_morse`; verify custom callbacks separately.
- [ ] **Evaluate and add WinKeyer support.** Select a model/protocol, check serial transmission requirements and test hardware availability, then add a provider with tests for abort, queue, disconnect, and speed configuration.
- [ ] **Verify CAT and Hamlib packaging on target platforms.** Run the Windows packaging script on Windows and check physical serial ports, firmware, and suspend/resume behavior on supported platforms.
- [ ] **Create a Windows proof of concept for MMTTY integration.** MMTTY Engine provides remote control through Win32 messages, including RX/TX characters and PTT/TX control; this is neither a portable Qt interface nor a network API. First verify received text and character direction, process start/termination, communication maintenance, and audio/COM resource sharing with the current MMTTY Engine 1.68a. The prototype should pass received text into logger fields without automatically submitting a QSO; consider transmission and SDK distribution only after checking license conditions and hardware tests. Details and sources: [user manual](docs_pl/Instrukcja_obslugi.md#rtty-i-mmtty).

### P3 — development and hardware validation

- [ ] **Develop Advanced SO2R.** The existing OTRSP controller provides basic TX/RX routing, band/mode synchronization, and AUX mapping; verify it in hardware, then consider configurable scenarios for two radios and separate keyboards for panels. Ensure safe behavior if the driver is lost, focus changes, or routing fails; do not switch paths or transmit without an explicitly configured route.
- [ ] **Add PTT, DVK, and audio-recording support.** Determine supported interfaces and integration with a radio or external controller; ensure transmission interruption and safe PTT shutdown on error, disconnect, or application close. Evaluate RX/TX recording, stereo audio for two radios, and possible TCI separately.
- [ ] **Verify SO2V on hardware.** Confirm the actual RF/PTT path, TX/keyer routing, and absence of transmission on an unintended VFO. Prepare a model matrix: radio with dual RX and radio with two VFOs without simultaneous dual RX.
- [ ] **Complete hardware SO2R switching.** OTRSP provides basic TX/RX commands and configurable AUX values, but does not directly control PTT or audio. Verify AUX operation with target hardware and determine PTT/audio switching integration separately, with safe behavior on failure or loss of the controller.
- [ ] **Verify SO2R on hardware.** Check two transceivers and CAT ports, keyer assignment, spot tuning, loss of A/B connectivity, and absence of command redirection to the other radio.
- [ ] **Evaluate the radio spectrum display as a band-map source.** Determine whether integration with a spectrum source (for example, FlexRadio) is worthwhile, select supported APIs and devices, and test load, latency, and behavior after connection loss.
- [ ] **Evaluate rotor control and heading calculations.** Determine supported controllers/protocols, required location data, and range (heading setting, rotation to a station, short/long path); prepare simulation tests and perform hardware validation before claiming support.

## Conclusions from logger comparison

A detailed comparison of DXLog/N1MM with the current implementation and the final,
prioritized work list for SO1R/SO2V are available in
[the SO1R/SO2V analysis](docs_pl/Analiza_SO1R_SO2V.md). The scope intentionally excludes
Advanced SO2R and multi-station operation.
