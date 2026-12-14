# Contest Definitions (YAML)

A contest definition is a YAML file that describes bands, modes, exchanges, and scoring. Ready-to-use examples: [contests/examples/](../contests/examples/).

To import a custom definition, use the application's File menu, then the contest-definition import option (files `*.yaml`, `*.yml`). The file is validated; errors include the path to the invalid setting (for example, `contest.exchange.sent[1].type`).

On first launch, the application creates a `contests` subdirectory in the application data directory and saves missing built-in definitions there. The default path is `~/.local/share/ContestLogger/contests/` on Linux or `%APPDATA%\ContestLogger\contests\` on Windows. You may place your own `.yaml` and `.yml` files there; they are read at startup and when a new log window is opened. Existing files are not overwritten at startup.
Import from the **Contest** menu or **New log** window also saves the YAML file in this directory. Every definition in the directory must have a unique `id`.

Create a new log with **File > New log...** (Ctrl+N): select a contest from the list of installed definitions (or use **Import YAML...**), set the station callsign and operators, club, start date, log name, Cabrillo categories, and sent exchange. Bands and modes in the categories come from the definition (`bands`, `modes`).

General rules:

- Only the keys described below are allowed. An unknown or duplicated key causes an error.
- Maximum file size: 1 MiB.
- Changing a file does not affect an existing log, which stores its own copy of the definition. To use the changes, create a new log or install the definition again.

## Skeleton

```yaml
schema_version: 1
id: my-contest
name: My Contest
description: Optional description.
bands: [160m, 80m, 40m, 20m, 15m, 10m]
modes: [CW, SSB]
exchange:
  sent:
    - {name: report, label: RST, type: rst, default: "599"}
    - {name: serial, label: Serial, type: serial, generated: true, width: 3}
  received:
    - {name: report, label: RST, type: rst}
    - {name: serial, label: Serial, type: integer, min: 1, max: 999999}
scoring:
  qso_points: 1
  serial_start: 1
  multipliers:
    - {type: prefix, per_band: true}
dupe_key: [callsign, band, mode]
```

## Main fields

| Key | Required | Description |
|---|---|---|
| `schema_version` | no | Schema version; currently only `1`. |
| `id` | yes | Identifier: lowercase letters, digits, `_`, or `-`; starts with a letter or digit. |
| `name` | yes | Display name. |
| `description` | no | Description. |
| `bands` | yes | List of allowed bands, for example `[40m, 20m]` (stored in lowercase). No duplicates. |
| `modes` | yes | List of modes, for example `[CW, SSB, RTTY]` (stored in uppercase). |
| `exchange` | yes | Sent and received exchanges (see below). |
| `scoring` | yes | Scoring and multipliers. |
| `dupe_key` | no | Duplicate key. Allowed: `callsign`, `band`, `mode`. Must include `callsign`. |
| `cabrillo` | no | Map with the key `contest`: official contest identifier in the Cabrillo header (for example, `cabrillo: {contest: CQ-WPX-CW}`). Letters, digits, `_`, `-`; stored in uppercase. Without this key, export uses the uppercase `id`. |

Cabrillo modes: SSB/USB/LSB are exported as `PH`, RTTY as `RY`, DATA/FT8/FT4/PSK as `DG`; CW, FM, and AM are unchanged. Other modes block Cabrillo export.

The Cabrillo 3.0 header is populated automatically: `CONTEST` from `cabrillo.contest`, and `CALLSIGN`, `LOCATION`, `CLUB`, `OPERATORS`, `SOAPBOX`, and `CATEGORY-*` from the log properties (New log / Log properties). `NAME`, `EMAIL`, `ADDRESS*`, and `GRID-LOCATOR` come from the station settings (Operator and station). `CLAIMED-SCORE` is calculated from the definition's scoring, and `CREATED-BY` contains the application version. Missing categories are inferred from QSOs: band (a single band or `ALL`), mode (a single mode or `MIXED`), and power from the station settings (`HIGH`/`LOW`/`QRP`). For `SINGLE-OP`, the defaults are `NON-ASSISTED`, `ONE`, and `OPERATORS` equal to the station callsign. QSOs are exported chronologically; QSOs without a radio frequency receive the lower edge of the band (for example, `1800` for 160m).

## Exchange (`exchange`)

The section contains two non-empty lists of fields (32 maximum each):

- `sent` — the exchange sent by your station. In the entry window, it is the editable "Snt ..." field and is remembered between QSOs.
- `received` — the exchange received from the contacted station.

### Field options

| Option | Applies to | Description |
|---|---|---|
| `name` | all | Required. Lowercase letters, digits, `_`; starts with a letter. Unique within the list. |
| `type` | all | Required. Field type (see below). |
| `label` | all | Interface label. Defaults to `name`. |
| `required` | all | `true` (default) or `false`. A blank optional field is not included in the log. |
| `required_when` | received only | Condition under which the field is required; when it does not match, the field is optional. |
| `when` | sent only | Station-location condition under which the field is sent; use it for alternate station exchanges. |
| `default` | sent only, not generated | Default value; must satisfy the field rule. |
| `generated` | sent `serial` only | The number is sent automatically. |
| `width` | all | Maximum number of characters (0–32). For `serial`, left-pads with zeros (`001`). |
| `min`, `max` | `integer`, `serial` | Numeric range (non-negative, `min` <= `max`). `0` means no limit. |
| `pattern` | all | Regular expression (PCRE) matched against the entire uppercase value. Overrides the built-in type rule. |
| `values` | `enum` only | List of allowed values. Required for `enum`, forbidden for other types. |

### Field types (`type`)

| Type | Validation |
|---|---|
| `rst` | `RS`/`RST`: `[1-5][1-9]` or `[1-5][1-9][1-9]`, for example `59`, `599`. |
| `serial` | Ordinal number. In `sent`, it must have `generated: true`. In `received`, it behaves as an integer. |
| `integer` | Integer >= 0, with optional `min`/`max`. |
| `text` | Any text (limited by `width`/`pattern`). |
| `grid` | Grid locator: `AA00` or `AA00AA` (letters A-R / A-X). |
| `callsign` | Callsign: `[A-Z0-9/]{3,}`. |
| `enum` | One of the values in `values`. |

### RST report

- A `received` field of type `rst` is not shown in the QSO entry screen. The received report is set equal to the sent report (`rst` field in `sent`); without a sent `rst`, the application inserts 59 for phone modes or 599 for CW/digital modes.
- In Cabrillo, the RST report is placed in a separate column, while the rest of the exchange is printed as values without field names.
- A sent `rst` field is automatically set to 59/599 according to the mode if it contains one of those values.

### Tips

- If the sent exchange is mandatory for the contest (for example, DOK, zone, or power), do not set `required: false`, because a blank field will not appear in the QSO table or Cabrillo.
- Field order in `sent` and `received` determines their order in the QSO table and Cabrillo.
- `required_when` defines a requirement condition; it does not hide the field in the form.
  Allowed condition keys are described in the scoring section.

## Scoring (`scoring`)

| Key | Default | Description |
|---|---|---|
| `qso_points` | `1` | Points per QSO (>= 0). |
| `qso_point_rules` | none | Conditional point rules; the first matching rule wins. Without a match, `qso_points` is used. |
| `serial_start` | `1` | First generated serial number (>= 1). |
| `multipliers` | none | List of multipliers. |
| `multiplier_band_weights` | none | Positive weights for multipliers on specified bands; used instead of a plain multiplier sum when calculating the final score. |

Without `multiplier_band_weights`, the final score = total points × number of multipliers (without multiplier definitions: total points). When weights are set, the total points are multiplied by the sum of per-band multipliers multiplied by the weight for that band; unspecified bands have weight `1`.

### Exchange and scoring conditions

Conditions are written as a `key: value` map; all supplied conditions must match (AND). Keys are compared case-insensitively, `band` is normalized to lowercase, and exchange values and CTY metadata are normalized to uppercase.

| Key | Meaning |
|---|---|
| `band`, `mode` | QSO band or mode. |
| `continent` | Continent resolved through `wl_cty.dat`. |
| `dxcc`, `country` | DXCC entity name from `wl_cty.dat` (`country` is an alias for `dxcc`, not an independent country catalog). |
| `cq_zone`, `itu_zone` | Zone resolved through `wl_cty.dat`. |
| `station.dxcc`, `station.country` | DXCC entity/country of your station, from its callsign in `wl_cty.dat`. |
| `station.continent`, `station.cq_zone`, `station.itu_zone` | Continent and zones of your station. |
| `same_dxcc`, `same_country`, `same_continent`, `same_itu_zone` | `true`/`false`, respectively comparing entity, country (DXCC alias), continent, or ITU zone of both stations. `same_itu_zone` requires an `itu_zone` field in both sent and received exchanges. |
| `has_received.<name>` | `true` if the received-exchange field `<name>` is not blank; useful for rules based on exchange variants. |
| `station.station_class`, `station_class` | The home station class, if the profile resolver provides it (for example, `state`, `dx`, `maritime`). |
| `exchange.<name>`, `received.<name>` | Received-exchange value for field `<name>`. |

`required_when` for a received-exchange field uses the same format. If the condition matches, the field is required; if it does not match, the field is optional. Unknown keys and references to nonexistent fields are rejected when the definition is imported.

```yaml
exchange:
  sent:
    - {name: report, type: rst, default: "599"}
  received:
    - {name: report, type: rst}
    - name: state
      label: State
      type: text
      required: false
      required_when:
        continent: NA
scoring:
  qso_points: 1
  qso_point_rules:
    - points: 5
      when: {continent: NA, band: 20m}
    - points: 3
      when: {country: United States}
```

In the example, the `state` field is required for contacts from North America. A QSO with NA on 20 m earns 5 points; otherwise a match for the `United States` entity earns 3; a QSO without a matching rule earns the base value. Rules are evaluated from top to bottom, so place more specific conditions before general ones. Geographic conditions require a loaded `wl_cty.dat`; if the contacted station's metadata is unavailable, the rule does not match. `station.*` and `same_*` conditions compare the callsign recorded in the QSO with the contacted station's callsign. `country` is currently a CTY/DXCC entity name, not an independent catalog of sovereign states.

### Multipliers

| Option | Description |
|---|---|
| `type` | `exchange`, `exchange_prefix`, `prefix`, `dxcc`, or `country`. `country` and `dxcc` use entities from `wl_cty.dat`. |
| `field` | For `exchange` and `exchange_prefix`: field name from `received`. `exchange` uses the entire value; `exchange_prefix` uses the first alphabetic letter of the value (the value `NM` does not award a multiplier). |
| `per_band` | `true` — count the multiplier separately on each band; default `false`. |
| `per_mode` | `true` — count the multiplier separately for each mode; default `false`. May be combined with `per_band`. |
| `when` | Optional condition using the same syntax as `qso_point_rules`; if it does not match, the QSO does not award this multiplier. |
| `exclude` | List of excluded values for `dxcc`/`country`; excluded values are not counted. |

The `prefix` type uses the callsign prefix (WPX rules, for example `SP9`). `multiplier_band_weights` accepts a map of bands to positive weights, for example `{80m: 4, 40m: 3, 20m: 2}`. Two identical multipliers of the same type and field cannot be defined.
The `dxcc` and `country` types use the entity name resolved from `wl_cty.dat`; they require CTY data supplied by the application's resolver. The key may therefore be counted separately by band, mode, or both dimensions.

A sent-exchange field may use `when` with a `station.*` condition. The field is omitted for a different location, and if CTY cannot resolve the station's own location, the QSO is rejected with an error rather than saving an incomplete exchange. Alternative fields should be mutually exclusive, for example:

```yaml
exchange:
  sent:
    - {name: report, type: rst, default: "599"}
    - name: state
      type: text
      when: {station.country: "United States"}
    - name: province
      type: text
      when: {station.country: Canada}
```

## Duplicate key (`dupe_key`)

By default, a QSO is a duplicate if the same callsign has already been entered in the log. Adding `band` and/or `mode` makes a duplicate count only on the same band and/or in the same mode.

```yaml
dupe_key: [callsign, band]        # duplicate = same callsign on the same band
```

## Examples

A sample profile does not replace the current rules. Before the contest, verify the edition, category, exchange, and Cabrillo identifier; examples describe their limitations in `description`. In particular, geographic scoring requires a valid `wl_cty.dat`, and some country- or entrant-category-dependent multipliers may remain manual or provisional. A definition specifies allowed bands and modes but does not validate allowed Cabrillo category combinations for a given rule set; set them according to the contest's current edition.

Exchange with zone and zone/DXCC multipliers (CQ WW):

```yaml
exchange:
  sent:
    - {name: report, label: RST, type: rst, default: "599"}
    - {name: zone, label: CQ Zone (station), type: integer, min: 1, max: 40}
  received:
    - {name: report, label: RST, type: rst}
    - {name: zone, label: CQ Zone, type: integer, min: 1, max: 40}
scoring:
  qso_points: 0
  qso_point_rules:
    - {points: 0, when: {same_country: true}}
    - {points: 2, when: {same_continent: true, continent: NA}}
    - {points: 1, when: {same_continent: true}}
    - {points: 3, when: {same_continent: false}}
  multipliers:
    - {type: exchange, field: zone, per_band: true}
    - {type: dxcc, per_band: true}
```

Per-band multiplier weights (WAE profile example):

```yaml
scoring:
  qso_points: 1
  multiplier_band_weights: {80m: 4, 40m: 3, 20m: 2, 15m: 2, 10m: 2}
  multipliers:
    - {type: dxcc}
```

Field with an enumerated value and grid locator:

```yaml
exchange:
  sent:
    - {name: report, label: RST, type: rst, default: "599"}
    - {name: grid, label: Grid (station), type: grid, width: 6}
  received:
    - {name: report, label: RST, type: rst}
    - {name: cls, label: Class, type: enum, values: [A, B, C]}
    - {name: grid, label: Grid, type: grid}
```

Custom pattern (DOK: letter followed by two digits or serial number):

```yaml
- {name: exchange, label: DOK or serial, type: text, pattern: "[A-Z][0-9]{2}|[0-9]{1,4}"}
```

## Common errors

| Message | Cause |
|---|---|
| `... is not a supported setting` | Typo or unsupported key. |
| `serial fields in sent exchange must be generated` | A `sent` `serial` field without `generated: true`. |
| `generated is only valid for sent serial fields` | `generated` used outside `sent` + `serial`. |
| `default is only valid for non-generated sent fields` | `default` in `received` or in a generated field. |
| `values is required for enum fields` | `enum` without a `values` list. |
| `references unknown received field` | An `exchange` multiplier refers to a nonexistent `received` field. |
| `dupe_key must include callsign` | Missing `callsign` in the duplicate key. |
