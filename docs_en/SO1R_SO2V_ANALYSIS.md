# SO1R/SO2V Feature Analysis

## Scope

This comparison covers features useful to a single operator working on one
radio: SO1R (one operating context) and SO2V (two VFOs, two QSO contexts,
shared radio). It does not treat Advanced SO2R features, multioperator
operation, or control of two independent transmitters as requirements for
this scope.

Contest Logger's status was assessed from the current feature description,
code, and tests in the repository. “Implemented” means a software feature;
it does not mean confirmed operation on every radio model. Manufacturer
documentation describes DXLog and N1MM capabilities; it is neither a list of
mandatory requirements nor a guarantee that every feature fits every contest.

## Comparison

| Work area | DXLog / N1MM | Contest Logger | Assessment |
|---|---|---|---|
| Contest logging, dupe check, exchanges, scoring, multipliers, and export | Basic feature set of both loggers | Implemented, with YAML contest definitions, QSO editing and validation, and Cabrillo/ADIF export | Implemented |
| Radio control and SO1R | CAT, one context, and band map | Hamlib CAT, radio status, tuning, and SO1R form | Implemented in software; radio-model coverage requires hardware tests |
| SO2V: independent contexts and VFOs | DXLog and N1MM support two VFOs/contexts; DXLog also describes dual-RX radios and model dependencies | Two QSO contexts, VFO frequencies, separate band maps, CAT focus switching, and dual-RX support signaling | Partially implemented: subreceiver control and audio selection/routing are missing |
| Run/S&P, keys, and automation | ESM, messages, automatic state switching, and Run/S&P features | Run/S&P, F1–F8 macros, CW ESM, CW Auto CQ, and switching to S&P after a frequency change | Implemented; voice DVK and ESM for digital modes are unavailable |
| Call sign recognition and duplicates | Check Partial, SCP/prefill data, and near-call checks, including N+1 in DXLog | Check callsign, partial suggestions from SCP/call history/log, dupe, and multiplier checks | Partial: N+1 similar-call search is missing |
| Spots, clusters, and band/VFO change decisions | Band maps, multiple spot sources, filtering, and spot navigation | Multi-connection cluster/skimmer, band map, filters, navigation, and Needed QSO / Mult by band and mode | Main features implemented; missing a manual S&P queue that retains the call sign and frequency |
| Pace and score during a contest | Live pace, per-Run/S&P statistics, and comparison with a target | Rate, QSO graph, band, point, and multiplier summary | Partial: pace/score target and comparison with a target log are missing |
| RTTY and other digital modes | DXLog and N1MM describe decoder integration, RX windows, and call/exchange capture | Contest definitions can include RTTY, but no decoder/modulator or modem integration exists | Missing |
| Keyer and station devices | DXLog/N1MM describe, among others, WinKeyer; extensive audio/PTT control is hardware-dependent | Hamlib keyer, cwdaemon/UDP and Mock; OTRSP controls TX/RX, band, mode, and AUX; WinKeyer, DVK, subreceiver control, contest recording, and rotator are missing | Partial; OTRSP requires hardware tests, and the remaining integrations are not implemented |
| Spectrum as an aid for frequency selection | DXLog describes spectrum overlaid on the band map for supported radios/SDRs | No spectrum source or spectrum in the band map | Missing, optional feature |

## Conclusions

Contest Logger already has a usable core for SO1R and basic SO2V. The biggest
gaps affecting operator pace and accuracy are call-sign error checking,
working with deferred S&P stations, and lack of digital-mode support. In
SO2V, it is essential to distinguish form/VFO focus from control of what the
operator hears: the current CAT focus selection does not enable the
subreceiver or switch the audio path. Those last features require explicit
radio-model or controller support and hardware testing.

## Final Implementation List

Priority indicates implementation order within the SO1R/SO2V scope, not a
promise of timing.

### P1 — Operating workflow without hardware requirements

- [ ] **Add N+1 call-sign checking.** Search candidates in the active log,
  SCP, and call history using edit distance of at most 1 (insertion,
  deletion, substitution, or adjacent transposition). Show candidates and
  dupe/mult status; never substitute or confirm the call sign automatically.
  Criterion: tests for every error type, exact match, multiple candidates,
  dupe, and no match.
- [ ] **Add an S&P notes queue.** Allow the call sign to be retained with band,
  frequency, mode, and time; reselect an entry, tune the appropriate VFO,
  and transfer the call sign to the form. Support deletion and duplicates,
  and never log a QSO without explicit operator action. Criterion: SO1R and
  SO2V tests for selection, tuning, reopening the log, and cancellation.

### P2 — Significant application extensions

- [ ] **Add digital-mode integration, starting with RTTY.** Separate the
  decoder interface from the form; display received text, highlight dupe/
  multiplier status, and allow the operator to move the call sign/exchange
  into fields with a click. Preserve macros and appropriate ESM behavior for
  the mode. The first scope should cover one decoder and SO1R; add SO2V and
  multiple RX windows only after confirming audio/FSK constraints. Reception
  must never confirm a QSO automatically. Before selecting an integration,
  compare portable APIs (for example, FLDigi) with MMTTY's platform constraints.
- [ ] **Extend SO2V control to subreceiver and audio.** Add radio-capability
  state and controls for enabling the subreceiver and selecting audio (VFO
  focus, both channels, or listening to one VFO), independently of form
  focus. Do not send commands unsupported by the radio; preserve a safe,
  explicit transmit-VFO selection. Criterion: Mock backend tests for
  supported/missing capabilities and a test matrix on dual-RX radios and
  devices without simultaneous reception.
- [ ] **Add a WinKeyer provider.** Handle port configuration, speed, queue,
  interruption, end of transmission, and disconnection. Criterion: protocol/
  provider tests and trials with a physical keyer before declaring support.
- [ ] **Expand rate statistics.** Add an optional QSO/hour target and
  comparison of pace or score with a loaded target log; clearly distinguish
  a projection from the official contest result. Confirm the value of this
  feature on logs with different durations and operating breaks.

### P3 — Optional station integrations

- [ ] **Add DVK/PTT and audio recording.** Establish supported interfaces,
  peripherals, and formats; handle immediate interruption and safe PTT
  shutdown on error, disconnection, and program close. For SO2V, verify
  whether recording distinguishes main and subreceiver audio.
- [ ] **Evaluate spectrum on the band map.** Select supported API/model,
  measure latency and load, and behavior after loss of the source. Do not
  block the basic band map when spectrum is unavailable.
- [ ] **Evaluate rotator control.** Select the protocol and range (short/
  long-path bearing), add simulation and hardware testing before exposing
  control from the form or a spot.

Outside this list remain Advanced SO2R, antenna and audio switching between
two radios, dueling-CQ scenarios, and multi-station features. They are not a
requirement for SO1R/SO2V completeness.

## Sources

Manufacturer documentation checked November 26, 2026. Product features depend
on version and hardware configuration.

- [N1MM Logger+ — feature list](https://n1mmwp.hamdocs.com/n1mm-features/) — SO2V,
  two VFOs, ESM, band map, N+1 checking, digital decoders, and keyer.
- [DXLog — Getting started](https://dxlog.net/docs/index.php?title=Getting_started) —
  SO1R/SO2V, Run/S&P, ESM, band map, and radio requirements.
- [DXLog — Operating](https://dxlog.net/docs/index.php?title=Menu_Operating) —
  VFO focus, subreceiver, and operating control.
- [DXLog — Windows](https://dxlog.net/docs/index.php?title=Menu_Windows) —
  Check Partial/N+1, S&P, rate, band map, and digital windows.
- [DXLog — Radios and Peripherals](https://dxlog.net/docs/index.php?title=Radios_and_Peripherals) —
  radio-model and controller capability differences.
- [Contest Logger — implemented features](../FUNKCJONALNOSCI.en.md) and
  [current TODO](../TODO.md).
