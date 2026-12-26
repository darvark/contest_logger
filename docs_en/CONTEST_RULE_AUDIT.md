# Contest Rule Audit

Status as of 2026-10-21. The audit compares YAML definitions with available
rules and application tests. A “partial” rating does not mean certification
or a guarantee that the organizer will accept the log.

## Changes Introduced by the Audit

- IARU HF now distinguishes points for the same ITU zone, a different ITU
  zone, intercontinental contacts, and HQ/official stations. It requires
  comparison of the received zone with the entrant's own zone and recognition
  of an HQ exchange.
- EUDX has 2/10/3/5 points for the entrant's own country, another EU country,
  a country on the same continent, and another continent, respectively.
  Region and DXCC multipliers per band were added.
- For stations outside Germany, WAG awards one point for a QSO with Germany;
  the multiplier uses the first letter of DOK, ignores digits preceding the
  letter, and does not count `NM`.
- ARRL DX has additional CW/SSB profiles for W/VE entrants: sent
  state/province, received DX station power, and DXCC multiplier per band,
  excluding the USA and Canada. Existing ARRL DX profiles continue to support
  DX entrants and state/province multipliers per band.
- ARRL 10m distinguishes the exchange and multiplier by contacted-station class
  (Mexican states/provinces and W/VE, DX serial, ITU region for `/MM`), with
  CW/SSB scoring and per-mode multipliers. The Mexican state-code list comes
  from ARRL; station classes are determined by CTY and `/MM` suffix.
- ARRL RTTY Roundup declares RTTY-only operation on 80/40/20/15/10 m,
  RST plus state/province or serial exchanges, 1 point per QSO, and whole-log
  state/province and DXCC multipliers excluding the USA and Canada.
- EUDX limits region entries to the currently published `FR20` and `NL13`
  codes.
- IARU HF now requires exactly one received variant: the ITU zone or the
  HQ/official field. It does not yet validate an authoritative list of HQ
  callsigns or operator-category restrictions.
- WAE profiles award QTC points and weighted DXCC multipliers: 80 m ×4,
  40 m ×3, other bands ×2. They do not yet resolve QSO eligibility by entrant
  region or an authoritative list of WAE countries/call areas.
- The default result for IARU HF and EUDX profiles was changed to zero when
  geography or the required exchange cannot be determined. This prevents
  unsupported scoring from being displayed.
- Regression tests were added for the scoring cases and for the exact Cabrillo
  QSO line across all 24 YAML files. The test also checks the configured
  duplicate key; it does not replace independent certification of the full
  scoring implementation.

## Contest Profiles

| Profile | Assessment and Remaining Limitations |
|---|---|
| ARRL 10 Meter | The 2026 profile distinguishes exchange and multiplier by contacted-station class; 4 points for CW, 2 for Phone, and multipliers per mode. Mexican codes are limited to the ARRL list. It still depends on current CTY data, particularly for station class and `/MM`. |
| ARRL RTTY Roundup | The profile uses RST plus state/province for W/VE contacts and RST plus serial for DX contacts, 1 point per QSO, whole-contest state/province and DXCC multipliers excluding the USA and Canada, and duplicate checking once per band. It does not enforce the 24-hour operating limit or two-break off-time rule. |
| ARRL DX CW, SSB | 3 points/QSO. The `arrl-dx-cw.yaml` and `arrl-dx-ssb.yaml` profiles support DX entrants: sent power, received state/province, exchange multiplier per band. The `arrl-dx-cw-w-ve.yaml` and `arrl-dx-ssb-w-ve.yaml` profiles support W/VE entrants: sent state/province (2–3 uppercase letters), received power of 1–1500 W, DXCC multiplier per band excluding the USA and Canada. Tests cover the exchange, scoring, new multiplier, per-band deduplication, excluded entities, and rejection of invalid power. Entrant category and eligibility are not validated; correct DXCC requires current CTY. |
| ARRL Sweepstakes CW, Phone | The 2026 profiles declare serial/precedence/check/section, 2 points, 85 sections, and whole-log call-sign duplication. Tests cover the section, multiplier, and export without RST. Geographic eligibility, time limit, and precedence/category consistency are not enforced. |
| CQ WW CW, SSB | The 2026 profiles contain 3/1/2/0 scoring and zone/country multipliers per band. Mode separation means a per-band/mode dupe does not combine CW and SSB. CTY/DXCC remains a dependency, and the maritime-mobile station rule (zone-only multiplier) is not enforced. |
| CQ WPX CW, SSB | The 2026 profiles contain serial, continent/country/band-dependent scoring, and WPX prefix multiplier across the contest; duplicate checking is per band/mode. Independent tests do not cover every scoring branch or all geographic exceptions. |
| EUDX | Scoring and both multiplier types are complete; region is limited to `FR20` and `NL13`. EU country and DXCC remain dependent on CTY data and manual selection of the appropriate exchange field. |
| EUHFC | The 2026 profile contains first-license year, 1 point for a European contact, zero outside Europe, and year multiplier per band regardless of mode. It requires correct continent data; it does not enforce agreement between the operator's year and an independent source. |
| IARU HF | Scoring of 1/3/5, zone/HQ multipliers per band, and exactly one received exchange variant are implemented. The profile does not yet confirm that an HQ/official value corresponds to an authorized station or model operator-category restrictions. |
| SP DX — SP station | The 2026 profile declares RST/province and RST/serial exchanges, 0 points in-country, 1 in Europe and 3 outside Europe, and DXCC per band. It depends on CTY/DXCC classification. |
| SP DX — EU/DX station | The 2026 profile declares RST/serial and RST/province exchanges, 3 points for a QSO with an SP station, and province multiplier per band. |
| WAG | The DX profile reflects serial/DOK or NM exchange, 1 point for a QSO with Germany, district-letter multiplier per band/mode, and exclusion of NM. **No separate German-entrant profile exists**, as German entrants have a different exchange and DXCC/WAE multipliers. |
| WAE CW/SSB/RTTY | Serial exchange, persistent QTC, `QTC:` export, 1 point per QTC message, and DXCC multipliers with band weights (80 m ×4, 40 m ×3, remaining bands ×2). The profiles do not yet model QSO eligibility by entrant region or an authoritative WAE/country/call-area list; the score is not certified and `CLAIMED-SCORE` may be incomplete. |
| `general-logging`, `grid-field-day`, `serial-sprint` | Examples and engine test profiles, not definitions of real contest rules. |

## Cabrillo and Duplication

Tests check the order and content of the QSO line for all 24 YAML files,
including profiles without RST and profiles with multi-element exchanges.
Verification does not include upload to the organizer's service, an independent
Cabrillo parser, or completeness of all category-dependent headers. Profile
duplicate keys have been explicitly checked: Sweepstakes by call sign,
others by call sign/band/mode. Full scoring tests of duplicate rules for
each contest remain to be added.

## Sources

- [CQ WW — rules](https://cqww.com/rules/)
- [CQ WPX — rules](https://cqwpx.com/rules/)
- [ARRL Sweepstakes — rules PDF](https://contests.arrl.org/ContestRules/SS-Rules.pdf)
- [ARRL DX — rules PDF](https://contests.arrl.org/ContestRules/DX-Rules.pdf)
- [ARRL 10 Meter — 2026 rules PDF](https://www.arrl.org/files/file/Contest%20Rules%20PDFs/2026/10%20Meter%20Rules%20v%202_0%20-%202026.pdf)
- [ARRL RTTY Roundup — rules and contest page](https://www.arrl.org/rtty-roundup)
- [ARRL contest multipliers — 10 Meter](https://contests.arrl.org/contestmultipliers.php?a=xe)
- [IARU HF — rules PDF](https://contests.arrl.org/ContestRules/IARU-HF-Rules.pdf)
- [SP DX — 2026 rules](https://spdxcontest.pzk.org.pl/2026/rules.php)
- [EUDX — rules](https://www.eudx-contest.com/rules/)
- [DARC WAE — rules](https://www.darc.de/der-club/referate/conteste/wae-dx-contest/en/wae-rules/)
- [EUHFC — current rules PDF](https://euhf.s5cc.eu/rules/euhfc_rules_latest.pdf)
- [DARC WAG — rules](https://www.darc.de/der-club/referate/conteste/wag-contest/en/rules/)
