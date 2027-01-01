# Contest Logger — User Guide

> **Incomplete English translation:** Some sections still contain untranslated
> Polish text. For reliable instructions, use the
> [Polish user guide](../docs/Instrukcja_obslugi.md).

Document version: 0.2.0 (matches `project(VERSION 0.2.0)` in `CMakeLists.txt`).

Contest Logger is a cross-platform (Linux, Windows) contest logger for amateur
radio, written in C++20/Qt 6. The window layout and operation are modeled on
DXLog: a central log window, QSO-entry panel, F1–F8 keys, bandmap,
Check callsign/Check partial windows, statistics, and contest-score summary.
Data is stored in an SQLite database, and contest rules are in YAML files.

## Table of contents

1. [Installation and startup](#1-installation-and-startup)
2. [Application files and locations](#2-application-files-and-locations)
3. [Quick start](#3-quick-start)
4. [Main window](#4-main-window)
5. [New log and log properties](#5-new-log-and-log-properties)
6. [Entering and editing QSOs](#6-entering-and-editing-qsos)
7. [Radio (CAT), SO2V, and SO2R](#7-radio-cat-so2v-and-so2r)
8. [DX Cluster and bandmap](#8-dx-cluster-and-bandmap)
9. [CW keyer and F1–F8 messages](#9-cw-keyer-and-f1f8-messages)
10. [Support data](#10-support-data)
11. [Cabrillo 3.0 and ADIF export](#11-cabrillo-30-and-adif-export)
12. [Backups and recovery](#12-backups-and-recovery)
13. [Menu — complete command list](#13-menu--complete-command-list)
14. [Keyboard shortcuts](#14-keyboard-shortcuts)
15. [Configuration options (QSettings)](#15-configuration-options-qsettings)
16. [Configuration examples](#16-configuration-examples)
17. [Limitations and unimplemented features](#17-limitations-and-unimplemented-features)
18. [Troubleshooting](#18-troubleshooting)
19. [Regenerating screenshots](#19-regenerating-screenshots)

Related documents:

- [CONTEST_DEFINITIONS.md](./CONTEST_DEFINITIONS.md) — complete format description
  definition contest YAML,
- [BUILD_AND_RELEASE.md](./BUILD_AND_RELEASE.md) — building, packaging, and Hamlib,
  hardware test matrix,
- [NETWORKING_OPERATIONS.md](./NETWORKING_OPERATIONS.md) — installation and operation
  of the synchronization server on a trusted network, including firewall,
  backup, and recovery,
- [../Siec.md](../Siec.md) — protocol, implementation status
  and synchronization limitations,
- [../TODO.md](../TODO.md) — project task list.

**Help → User Guide** opens this guide without an internet connection. The document
list also contains
[panel-appearance plan and acceptance matrix](APPEARANCE_IMPLEMENTATION_PLAN.md).
The plan, feature list, and TODO are included with the application; links between them
work without the source directory.

---

## 1. Installation and startup

### Requirements

- CMake ≥ 3.21, a C++20 compiler (GCC, Clang, MSVC 2022), and a build tool,
- Qt ≥ 6.2: Core, Widgets, Sql, Network, SerialPort, LinguistTools; Test for tests,
- the Qt QSQLITE plugin with SQLite supporting UPSERT (≥ 3.24.0),
- yaml-cpp ≥ 0.7,
- optional Hamlib, version ≥ 4.6.3 recommended (CAT and CW through Hamlib).

For details and version-checking limitations, see
[requirements and versions](BUILD_AND_RELEASE.md#requirements-and-versions).

### Building on Linux (Ubuntu)

```sh
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-serialport-dev qt6-tools-dev qt6-l10n-tools \
  libqt6sql6-sqlite libyaml-cpp-dev libhamlib-dev
cmake --preset release
cmake --build --preset release
./build/release/contest_logger
```

Tests build i run in separate directory Debug:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure
```

Building without Hamlib: `-DLOGGER_ENABLE_HAMLIB=OFF`. Guide for Windows
(vcpkg, `windeployqt`) is located itself in [BUILD_AND_RELEASE.md](./BUILD_AND_RELEASE.md).

### Command-line options

| Opcja | Dzialanie |
|---|---|
| `--help`, `-h` | Displays help. |
| `--restore-backup <file.sqlite>` | Restores verified copy database i ends operation (application must be closed). |

### CMake options

| Opcja | Domyslnie | Znaczenie |
|---|---|---|
| `LOGGER_ENABLE_HAMLIB` | detected | Enables/disables support Hamlib. |
| `HAMLIB_INCLUDE_DIR`, `HAMLIB_LIBRARY` | — | Manual selection Hamlib. |
| `BUILD_TESTING` | `ON` in Debug, `OFF` in Release | Builds tests (`ctest`). |
| `CONTEST_LOGGER_BUILD_DOC_TOOLS` | `OFF` | Builds tool `doc_screenshots` to generating screenshots ekranu documentation. |

## 2. Application files and locations

Application uses directory data Qt (`QStandardPaths::GenericDataLocation`) i name
application `ContestLogger`:

| Data | Linux | Windows |
|---|---|---|
| Logs SQLite | pliki `.lcl` in selected locations | jw. |
| Copies automatic | `…/backups/<identyfikator-file>/automatic-RRRR-MM-DD.sqlite` | jw. |
| Downloaded `master.scp`, `wl_cty.dat` | directory data application | jw. |
| Settings (QSettings, INI) | `…/config/ContestLogger/ContestLogger.ini` | jw. |
| Definitions contest YAML | `…/contests/*.yaml`, `…/contests/*.yml` | jw. |

Przy first startup, also after installation package, application creates
directory data, file configuration i subdirectory `contests`, ale not creates log. Old settings
with `~/.config/ContestLogger/ContestLogger.conf` (Linux) or rejestru
`HKEY_CURRENT_USER\Software\ContestLogger\ContestLogger` (Windows) are one time
copied to new file INI. The originals remain without changes.

New log contains copies currently used data SCP, call history i CTY and
definition contest. Import or download data updates also copy in open
log. Przy opening log application uses exclusively data with its file, without
reading original files support. If not imported yet
SCP/CTY, new log not contains tych optional data.

Built-in definicje contest (23 pliki with `contests/examples/`) are compiled
in application i copied to podkatalogu `contests`, jesli ich missing. Existing
pliki not are overwritten. Application reads with this directory pliki `.yaml` i `.yml`
at startup and opening **New log**. You can tam add custom definicje
or modify existing. Nowe logs use with definition on disk; zapisane
logs preserve their rules in database. Invalid pliki i duplicate identifiers
are reported message. Both options import YAML save definition in this
same directory.

## 3. Quick start

1. **Options → Operator and station…** — wpisz your callsign, name, grid locator, class
   mocy and data contact to Cabrillo (e-mail, address).
2. **Radio → Radio A CAT settings…** — configure radio (Hamlib or *Mock* to
   tests) i click **Save & connect**.
3. **File → New log…** (`Ctrl+N`) — select contest with list, check callsign,
   categories Cabrillo i exchange sent, click **Create log**.
4. Enter callsign in field **Call**, move with Space to fields exchange, confirm
   `Enter`.
5. After contest: **File → Export Cabrillo…** — header Cabrillo 3.0 will be
   filled automatically.

## 4. Main window

![Main window](../docs/images/main-window.png)

Elements window (from left, from top):

| Element | Description |
|---|---|
| Bar toolbar | **Log** — name open log i button **Open log…**; **Active radio** — Radio A/B; **Run / S&P** — mode operation; **SO2V (dual VFO)**, **SO2R (two radios)**. |
| Yellow line statusu | Time UTC, callsign (i operator), name log, count QSO, points, multipliers i score. |
| Okno log (srodek) | Columns `Nr, UTC, Band, Mode, kHz, Call, Snt, Rcv, Mult, Pts`. Nowe multipliers marked on red. Double-click opens editing QSO. |
| Panel entry QSO | Header with VFO/radiem, frequency, band, mode i indicator `◀ TX`; fields Band, Mode, Call, exchange sent (Snt) i received; indicator `DUPE`/`NEW MULT`/`NEW`; button **Log ↵**; button **RX focus**. Active panel has czerwona border. |
| Line messages | Messages for operator (duplicates, errors validation) — instead okien modal. |
| F1–F8 bar | Shared CW and RTTY messages; right-click to edit. |
| Bar state | Station, state radio A/B (frequency VFO), state DX cluster. |

Windows tool (docki; can je move, detach i hide in menu
**Window**):

| Okno | Contents |
|---|---|
| **Check callsign** | Grid band × mode with marked, gdzie wpisany callsign was already worked; below spodem state („not in log”, duplicate). |
| **Needed QSO / Mult** | For each combination band i mode shows number different current spotow that are nowym QSO and number new multipliers. Click row sets filters bandmapy. |
| **Check partial** | Callsigns matching the entered fragment from Master.SCP/MASTER.CPY, call history and the log. White — new, green — worked on another band/mode, red — duplicate, bold — exact match. Click inserts the callsign into the Call field. |
| **Contest info** | Description aktywnej definition: band, modes, exchange, scoring, multipliers, key duplicates. |
| **Bandmap** | Spots: band, mode and continent filters, **New mult only**, sorting by frequency, time or azimuth, and **Hide worked**. Repeated spots are deduplicated by callsign, band and mode. Blacklisting uses a saved setting with no GUI editor. Columns: `kHz, Call, Age, Azimuth`. Gray — worked. |
| **Rate** | QSO/h with last 10 i 100 QSO, count QSO with last 60 i 10 minutes, sum QSO, speed CW and chart liczby QSO in successive 5-minutowych intervals last hour. Contains also summary QSO/points/multipliers per band i mode. |
| **Summary** | Tabela per band: QSO, points, multipliers, average; row TOTAL i **FINAL SCORE**. Przy kilku types multipliers each has separate kolumne, np. CQ Zone i DXCC in CQ WW. Separate counters are also visible on top bar i in summaries Rate. Wynik koncowy still uses with rules contest. |
| **DX Cluster announcements** | Raw, chronological list announcements cluster; dwuklik — navigation to spot. |

**Window → Restore default layout** restores default layout. Geometry window
i layout docks saved are at zamknieciu application.

After wczytaniu log scoring is restored with its QSO. Zapis new QSO
chronologically on end log updates punktacje, duplicates, multipliers
i row table incrementally; table preserves maximum 1000 najnowszych
records. Editing a QSO, change log or save requiring different order
uruchamia retry refresh state. Przy active filters table is
refreshed with with filtrow.

### Indywidualny wyglad panels — state wdrozenia

Application loads local settings colors i rozmiarow czcionek for
16 panels, independently for formularzy A/B i obu bandmap. Settings
obowiazuja also after dopisaniu QSO, odebraniu spot i zmianie contest.
Nie are czescia file log nor synchronization between stanowiskami.

Otworz **Opcje → Wyglad okien...** (**Options → Window appearance...**)
or select **Wyglad okien...** with menu kontekstowego panelu/fields.
Menu fields preserves Kopiuj/Wklej, a menu table log operacje QSO.
Otwarte can be jedno window edytora; next wywolanie selects in nim
wskazany panel.

1. Wybierz panel with list after left. Formularze A i B and bandmapy are osobne.
2. Enter color or uzyj **Wybierz...**. Paleta obsluguje transparency
   i shows zmiany on zywo; jej cancellation restores state sprzed otwarcia.
3. Ustaw size tekstu **8–32 pkt**. Formularze have osobne rozmiary
   callsign i exchange nadawanej/odbieranej; family fonts is zachowana.
4. Rozwin **Zaawansowane**, aby change colors znaczeniowe i dodatkowe
   rozmiary appropriate for panelu.
5. Zmiany are from razu visible in rzeczywistych panelach, ale yet
   niezapisane. You can przechodzic between panelami without utraty changes.

| Przycisk | Dzialanie |
|---|---|
| **Zastosuj** | Zapisuje zmiany all panels i pozostawia edytor open. |
| **OK** | Zapisuje all zmiany i zamyka only after sukcesie. |
| **Anuluj**, Escape, krzyzyk | Przywraca last zatwierdzony state, also after wczesniejszym Zastosuj. |
| **Domyslne** at roli | Usuwa jej nadpisanie; powiazane role can dziedziczyc bazowe wartosci panelu. |
| **Domyslne for window / all** | Resetuje podglad wybranego panelu / all panels, without zmiany dokowania. Reset also can anulowac. |

Bledny color is oznaczony message i blokuje save and zmiane panelu
to time poprawienia or resetu. Blad zapisu pozostawia window open;
can ponowic probe or anulowac zmiany. Zamkniecie application anuluje
niezatwierdzony podglad.

Preferencje are stored in `QSettings`, np.
`ui/appearance/summary/background`, `ui/appearance/summary/foreground`,
`ui/appearance/summary/fontPointSize` and
`ui/appearance/entryA/callsignPointSize`. Rozmiary wynosza 8–32 pt;
family fonts i oznaczenia znaczeniowe remain preserved.
Brak klucza oznacza wartosc domyslna or dziedziczona. Manual usuniecie
klucza poza programem works at nastepnym startup. Nieprawidlowe
wpisy zapisanych preferencji are pomijane with message
on bar state i in log diagnostycznym.

Kolory znaczeniowe are niezalezne from zwyklego tekstu. Przykladowe role
in `ui/appearance/<panel>/`:

| Panel | Role colors |
|---|---|
| `recentQsos` | `invalidForeground`, `multiplierForeground`, `selectionBackground`, `selectionForeground` |
| `checkPartial` | `dupeForeground`, `workedForeground` |
| `bandmapA`, `bandmapB` | `workedForeground`, `multiplierForeground`, `axisSelectedForeground` |
| `entryA`, `entryB` | `dupeForeground`, `dupeBackground`, `multiplierForeground`, `multiplierBackground`, `workedBandForeground` |
| `summary` | `currentBackground`, `currentForeground`, `totalBackground`, `totalForeground`, `resultBackground`, `resultForeground` |
| `greyline` | `ocean`, `land`, `night`, `home`, `target`, `path` |
| `rate` | `chartBackground`, `chartForeground`, `chartBar` |

Przy zmienionych kolorach application ostrzega o kontrascie zwyklego tekstu
ponizej **4,5:1**, also for fields, zaznaczenia i opisow axis/chart.
Uwzglednia transparency tekstu i tla. Ostrzezenie contains panel,
pare rol i zmierzony iloraz; trafia to log i on 15 sekund on pasek state.
W edytorze full list is dostepna in separate przewijanym field.
**Nie blokuje zapisu nor not changes colors automatically.** Nie is
to full control all combination colors znaczeniowych.

Niewazne QSO remain przekreslone, zaliczone spoty preserve kursywe,
a DUPE/NEW MULT still have oznaczenia tekstowe. Zaznaczenie uses wlasnej
pary colors also after przeniesieniu fokusu to formularza.

Przywrocenie ukladu docks restores default dokowanie i widocznosc panels,
ale not removes preferencji appearance, also at duzych fontach.
Zmiana file log with open edytorem preserves roboczy podglad;
Anuluj restores ostatnio zatwierdzony wyglad also in nowym log.
Settings remain local — tworzenie log not dolacza ich to file SQLite.
Przy duzych fontach formularze, panels i CW can otrzymac paski
przewijania; Summary pozwala przewijac also columns. Wiersze uwzgledniaja
wieksze fonty rol, np. niewaznego QSO, a fields i headers dostosowuja minima.
Sam podglad koloru not skaluje kolumn. Zmiany preserve wpisany text,
kursor, zaznaczenie, fokus, przewiniecie i current score.

Os bandmapy dopasowuje tick marks i spacing to fontu. Click labels
wskazuje wlasnie this stacje, also when several spotow has this sama
frequency. Przy missing miejsca part etykiet can zostac pominieta;
can powiekszyc panel or przyblizyc os kolkiem myszy. Podpis chart
Rate zawija itself below slupkami, without nakladania on chart.

Geometry has tests automatic at 8/32 pt i skali 100/150/200%,
also for niezaleznych panels A/B in SO1R/SO2V/SO2R i osobnych kolumn
multipliers CQ WW/IARU.
Pelny odbior on rzeczywistych ekranach Windows/Linux, also at
przenoszeniu between monitorami o roznym DPI, still remains to wykonania.
Integracja, tlumaczenia modulu i dokumentacja are ukonczone. Wyniki tests
and pozostaly manual odbior describes [plan appearance okien](APPEARANCE_IMPLEMENTATION_PLAN.md).

## 5. New log and log properties

**File → New log…** (`Ctrl+N`) opens window modeled on DXLog. Wybor contest
(definition YAML) odbywa itself exclusively tutaj, at zakladaniu log:

![Okno New log](../docs/images/new-log.png)

### Opening an existing log

**File → Open log…** (`Ctrl+O`, also button on bar toolbar) opens
window wyboru file `.lcl` with disk. You can also otwierac dotychczasowe pliki
`.sqlite`. Kazdy file contains exactly one log in formacie SQLite.
Otwarty log is remembered i loaded at nastepnym startup.
Zmiana file stops aktywna operation in network i Auto CQ. Plik already open
through inna instancje not can zostac open again. Anulowanie wyboru or
error file pozostawia dotychczasowy log open.

After **Create log** pojawia itself window **Save new log**: wskaz directory i nazwe
file. Rozszerzenie `.lcl` is added automatically, a name file without
rozszerzenia becomes nazwa log. Existing pliki not are overwritten.
Do name not is dopisywana date; next edycje contest can umieszczac
in osobnych directories or nazywac independently.

Plik contains also settings station i operator, exchange, categories Cabrillo,
macros CW/ESM i options operation operatorskiej. Konfiguracja sprzetu, network,
jezyka i ukladu okien remains lokalna.

Dawna wspolna database not is usuwana nor automatically konwertowana. Do przeniesienia
starszych logow uzyj eksportu ADIF/Cabrillo in poprzedniej version i import
**Create a new log…** in nowej. Import creates niezalezny file; not moves
historii audytu nor state synchronization starej database.

### Contest group

- **Search contests…** — filter list (name or identyfikator).
- Lista zainstalowanych definition contest; below lista description wybranej definition
  (band, modes, exchange sent i received).
- **Import YAML…** — import nowej definition with file (patrz
  [CONTEST_DEFINITIONS.md](./CONTEST_DEFINITIONS.md)). Zaimportowana definition
  pojawia itself on liscie i becomes zaznaczona.

### Station group

| Field | Description |
|---|---|
| Start date (UTC) | Data rozpoczecia log (domyslnie dzis, UTC). |
| Callsign | Znak used in this log (required, `A–Z 0–9 /`, maks. 20 callsigns). Domyslnie callsign with *Operator and station*. Zastepuje callsign globalny, when log is active. |
| Operators | Lista operatorow (Cabrillo `OPERATORS`). Puste at `SINGLE-OP` oznacza callsign station. |
| Club | Klub (Cabrillo `CLUB`), remembered for successive logow. |
| Location | Cabrillo `LOCATION` (np. `DX`, sekcja ARRL, state), zapamietywane. |
| Soapbox | Cabrillo `SOAPBOX`. |
| Log name | Proponowana name `ZNAK Zawody`, without date. Ostateczna nazwe okresla file wybrany in kolejnym window. Wlasciwosci istniejacego log not zmieniaja name file. |

### Category group

Wartosci kategorii Cabrillo 3.0:

| Field | Wartosci |
|---|---|
| Operator | `SINGLE-OP`, `MULTI-OP`, `CHECKLOG` |
| Assisted | `NON-ASSISTED`, `ASSISTED` |
| Band | `ALL` and band with definition contest |
| Mode | modes definition odwzorowane on `CW`, `SSB`, `RTTY`, `FM`, `DIGI`; at kilku emisjach also `MIXED` |
| Power | `HIGH`, `LOW`, `QRP` |
| Station | `FIXED`, `PORTABLE`, `MOBILE`, `ROVER`, `ROVER-LIMITED`, `ROVER-UNLIMITED`, `EXPEDITION`, `HQ`, `SCHOOL`, `EXPLORER`, `DISTRIBUTED` |
| Transmitter | `ONE`, `TWO`, `LIMITED`, `UNLIMITED`, `SWL` (active only for `MULTI-OP`, in innych przypadkach `ONE`) |
| Time | empty, `6-HOURS`, `8-HOURS`, `12-HOURS`, `24-HOURS` |
| Overlay | empty, `CLASSIC`, `ROOKIE`, `TB-WIRES`, `YOUTH`, `NOVICE-TECH`, `OVER-50` |

Ostatnio uzyte categories, klub, lokalizacja i contest are zapamietywane
(`newLog/*` in ustawieniach).

### Sent exchange group

Pola exchange nadawanej with definition (np. strefa, DOK, moc). Pola generowane
automatically (RST, number serial) are only opisane. Wartosci are validated
wedlug definition — errors blokuja utworzenie log.

### Log properties

**File → Log properties…** edytuje te same data for aktywnego log (without
zmiany contest):

![Okno Log properties](../docs/images/log-properties.png)

## 6. Entering and editing QSOs

1. Enter callsign in field **Call** (zamieniany on wielkie litery). Na biezaco
   aktualizuja itself *Check callsign*, *Check partial*, indicator
   `DUPE`/`NEW MULT`/`NEW` i suggestions with call history.
2. `Spacja` przechodzi: Call → next fields exchange odbieranej → with powrotem to
   Call (with marked tekstu).
3. `Enter` in field Call or in polach exchange (or button **Log ↵**) saves
  QSO. Dupe i errors validation are displayed in linii messages, a kursor
  wraca to blednego fields. Domyslnie duplicate not are saved; **Operating → Allow
  logging duplicate QSOs** pozwala zachowac je in log with 0 punktami i without new
  mnoznika. Opcja dotyczy also edycji QSO.
4. `Ctrl+W` czysci panel.

Pasmo i mode ustawiane are automatically with CAT. Emisja with radio nadpisuje
formularz only wtedy, when zmienila itself in radiu — manual wybor not is
nadpisywany co sekunde. RST domyslnie: `59` for fonii, `599` for CW/mode
cyfrowych. Wartosci exchange nadawanej are pamietane separately for kazdych contest
i each kontekstu (VFO A/B).

Numer serial is generowany automatically, poczawszy from `serial_start`
with definition.

### Editing a QSO

Double-click in row log opens window edycji:

![Editing a QSO](../docs/images/edit-qso.png)

You can change callsign, time UTC, band, emisje (ograniczone to definition),
frequency in Hz and exchange nadana i odebrana. Przy zapisie data are
validated, duplicates sprawdzane with pominieciem edytowanego QSO, a points
i text exchange recalculated. Bledy displayed are in window.

Kliknij right przyciskiem row log, aby oznaczyc QSO jako invalid or
przywrocic je to punktacji. Niewazne QSO remains in historii i synchronization,
ale not wplywa on points, multipliers nor eksport. Przywrocenie is validated
wedlug rules aktywnego contestu; QSO pozostajace duplikatem can wymagac
wlaczenia opcji zapisywania duplicates.

Polecenie **Operating → Undo last QSO change** (`Ctrl+Alt+Z`) cofa last
niecofniete utworzenie, editing, usuniecie or zmiane waznosci QSO in aktywnym
log. Zmiana i jej cofniecie remain in lokalnym audycie; cofniecie saves
nowa version QSO i is sent through zwykly outbox synchronization. Undo is
available for changes zapisanych after aktualizacji database to schematu 19. Nie cofa
changes przychodzacych with synchronization, which not zostaly wykonane through local
API zapisu QSO, nor not rozwiazuje istniejacych konfliktow synchronization.

## 7. Radio (CAT), SO2V, and SO2R

**Radio → Radio A CAT settings…** / **Radio B CAT settings…**

![Konfiguracja CAT](../docs/images/radio-cat.png)

| Field | Description |
|---|---|
Settings are podzielone on karty **Connection** i **Advanced**. W czesci
connections select backend, a for Hamlib zachowano wybor **model ID** i
**transportu**. Transport szeregowy shows port i speed; TCP shows host
i port `rigctld`.

| Field | Description |
|---|---|
| Backend | `Hamlib` or `Mock radio (testing)` (radio wirtualne: VFO A 14.025 MHz, VFO B 7.025 MHz). |
| Hamlib model ID | Numer modelu Hamlib (`rigctl -l`), 1–100000. `1` = Dummy, `2` = NET rigctl. |
| Transport | `Serial port` or `TCP / rigctld`. TCP wymaga modelu `2`, model `2` wymaga TCP. |
| Serial device / Baud rate | Port, np. `/dev/ttyUSB0` or `COM3`, i speed 1200–115200 (domyslnie 9600); speed is sprawdzana with zakresem obslugiwanym through model. |
| RTS / DTR | Sterowanie liniami szeregowymi Hamlib: `Unchanged` (domyslnie), `On` or `Off`. |
| Host / TCP port | Adres `rigctld` (domyslnie `127.0.0.1:4532`). |
| Connect automatically at startup | Automatyczne connection at startup. |
| Polling interval | Odstep odczytu statusu CAT (250 ms–5 s; domyslnie 1 s). |
| Connection timeout | Timeout Hamlib in ms (100–30000; domyslnie 3000). |

Przyciski: **Test** (one-time proba: frequency, mode, count VFO,
dual RX), **Save & connect**, **Disconnect**, **Save only**, **Cancel**.

Komunikacja with radiem works in separate watku. Brak data with CAT through ponad 5 s
oznaczany is in naglowku panelu jako **CAT STALE**.

### SO2V (dual VFO)

Dostepne, when connected radio udostepnia two VFO. Zaznacz **SO2V (dual VFO)**
— pojawi itself drugi panel QSO (VFO B) with wlasnym znakiem, band, mode,
wymiana i wskaznikiem duplicates. **RX focus A/B** selects active odbiornik.
Radio without jednoczesnego acceptance on dwoch VFO is oznaczane **SO2V, no dual
RX** i displayed is warning. SO2V i SO2R wykluczaja itself.

### SO2R (two radio)

Skonfiguruj i polacz Radio A i Radio B, potem zaznacz **SO2R (two radios)**.
Kazdy panel QSO is kierowany to swojego radio; **Active radio** selects radio
for bandmapy. Awaria jednego radio not stops drugiego. Nadawanie CW
automatically uses with radio aktywnego panelu QSO i its aktywnego VFO.
Przed zmiana radio nadawczego zatrzymaj trwajace CW; when queue is pusta,
keyer przelacza connection automatically wedlug configuration docelowego radio.

### Sterownik SO2R OTRSP

Wybierz **Radio → OTRSP SO2R controller…** i configure opcjonalny kontroler
OTRSP. Obslugiwane are connections szeregowe (9600, 8N1) and TCP. After wlaczeniu
application sends wybor radio TX i acceptance zgodnie with aktywnym panelem QSO, a also
zmiany band i mode. **Verify transmit radio before CW transmission** przed
przekazaniem CW to keyera odpytuje kontroler komenda `?TX`; missing potwierdzenia
wlasciwego radio blokuje nadawanie.

Tryb acceptance can podazac za radiem TX, wybierac only Radio A/B or kierowac
oba odbiorniki to stereo. Opcjonalne mapowanie bands on wyjscia `AUX` has format
`20m=1, 40m=2`; port AUX selects itself separately for each radio. Uzywaj AUX only
zgodnie with konfiguracja podlaczonego urzadzenia.

OTRSP not steruje rotatorem nor independently not zapewnia przelaczania PTT or
audio. Sprawdz konfiguracje i operation kontrolera przed praca on antenie;
zgodnosc zalezy from urzadzenia.

## 8. DX Cluster and bandmap

**Radio → DX cluster…**

![DX cluster](../docs/images/dx-cluster.png)

| Field | Description |
|---|---|
| Host | Adres server Telnet cluster (required). |
| Telnet port | Domyslnie `7300`. |
| Station callsign | Znak to logowania (domyslnie callsign station). |

Klient obsluguje negocjacje Telnet, prompt logowania, parsowanie linii
`DX de …`, save spotow in SQLite (stare spoty are removed) and automatic
retry laczenie (odstep rosnacy to 30 s). Aby pracowac with kilkoma clusterami,
select **Radio → DX cluster…** for each server; active connection for
wysylania selects itself above lista announcements. **Radio → Disconnect DX cluster**
disconnects all connections. Lista skonfigurowanych hostow is zapisywana
i again laczona at nastepnym startup. Kolumna **Source** in panelu
announcements wskazuje host i port pochodzenia spot; local skimmer udostepniajacy zgodny strumien
Telnet can dodac tak samo as cluster. Bandmapa scala powtorzenia wedlug
callsign, band i mode, zachowujac latest spot; panel announcements
preserves kazde zgloszenie with each connections.

Kolumna **Azimuth** shows kierunek from lokatora wlasnej station to polozenia
prefix with `wl_cty.dat`. Bez poprawnego lokatora or data CTY remains pusta;
is to kierunek przyblizony, niekoniecznie exact polozenie station.

Field above ogloszeniami sends pojedyncze komendy to wybranego connections, np.
`SH/DX` or spot `DX W1AW 14025.0 CQ TEST`. Komenda not can zawierac callsigns
konca linii. Spots can also wysylac through API uslugi, podajac callsign,
frequency i komentarz.

Bandmapa: `Ctrl+Up`/`Ctrl+Down` (or `Up`/`Down` in table) selects spot,
`Enter` or double-click inserts the callsign into the active panel and tunes the active
radio. **New mult only** ogranicza list to spotow, which rozpoznany multiplier
not was yet zaliczony. Okno **Check callsign** shows also `+M`
in komorkach band × mode, gdzie dany callsign przyniesie new multiplier; `M`
oznacza multiplier already zaliczony. Wynik zalezy from data exchange i CTY dostepnych
for danego typu mnoznika. **Operating → Next bandmap spot with a new multiplier** (`Ctrl+Alt+Down`)
przechodzi to nastepnego spot, which not is duplikatem i ktorego rozpoznany
multiplier not was yet zaliczony; wybor uwzglednia active filters and
przypisanie bandmapy to VFO/radio. Filtry band, mode i continent are niezalezne. Rozpoznanie continent
uses with zaladowanego `wl_cty.dat`; without pasujacego wpisu spot trafia to filtra
**Unknown**. Spots older niz 1 h not are displayed.

Okno **Needed QSO / Mult** zlicza osobne, current spoty wedlug band i mode:
column **New QSOs** shows stacje, which not zalicza key duplikatu
aktywnego contestu, a **New mults** — rozpoznane, yet niezaliczone klucze
multipliers. Powtorzenia this samej station/band/mode liczone are raz. Click
row sets band i emisje bandmapy, a jesli available is multiplier,
aktywuje **New mult only**.

The saved `dxCluster/spotBlacklist` setting contains callsigns separated by
commas, semicolons or spaces. An exact match hides a spot when either the station
or spotter callsign matches. There is currently no GUI editor for this setting.

## 9. CW keyer and F1–F8 messages

**Radio → CW keyer…**

![Konfiguracja keyera CW](../docs/images/cw-keyer.png)

| Field | Description |
|---|---|
| Provider | `Mock (testing)`, `cwdaemon`, `Hamlib`. |
| Host | Host cwdaemon or rigctld (domyslnie `127.0.0.1`). |
| UDP / rigctld port | cwdaemon: UDP `6789`; rigctld: TCP `4532`. |
| Hamlib model ID, Hamlib transport, Serial device, Baud rate | Parametry osobnego connections Hamlib for CW. |
| Hamlib serial RTS / DTR | Stan linii RTS i DTR (`Unchanged`, `On`, `Off`); available for transportu szeregowego i stosowane through Hamlib. |
| Speed (WPM) | Predkosc (domyslnie 25). |

Hamlib opens custom connection with radiem — jesli port szeregowy is already
zajety through CAT, uzyj `rigctld`. For cwdaemon i mocka next message is
wysylany only after potwierdzeniu konca nadawania; missing potwierdzenia in time
`oczekiwany × 3 + 3 s` stops queue with ostrzezeniem. For backendow
Hamlib uzywajacych ogolnego `wait_morse` queue nieblokujaco reads PTT
with wylaczonym cache; pozwala to obsluzyc abort i disconnect between odczytami.
Niestandardowe callbacki Hamlib uzywaja szacowanego time, dopoki ich semantyka
not will be zweryfikowana.

### Live CW input

`Ctrl+K` opens male window **Live CW input**, zastepujace dock
**CW messages / keyer**. Wpisywany or wklejany text is from razu kolejkowany
to nadawania, ze spacjami, without naciskania Enter i without rozwijania makr.
Nie selects itself osobnego radio: used is active radio i its VFO
with fokusem RX; in SO2R radio wynika with aktywnego panelu QSO. Wymagana is mode
CW i connected keyer. Ograniczenie cwdaemon to VFO A still obowiazuje.

`PageUp` zwieksza, a `PageDown` zmniejsza speed o 1 WPM (zakres 5–80).
W mode CW current speed is widoczna at zegarze on top bar.
Skroty work also in window nadawania.

Tekstu already przekazanego to keyera not can edytowac. Enter czysci visible
field on kolejna linie, not przerywajac nadawania. `Esc` stops nadawanie,
czysci queue i field; when nic not is nadawane nor zakolejkowane, `Esc`
chowa window. Rozpoczecie recznego wpisywania disables Auto CQ.

### F1–F8 messages

| Klawisz | Etykieta | Domyslny text |
|---|---|---|
| F1 | CQ | `CQ TEST {MYCALL} {MYCALL} TEST` |
| F2 | Exch | `{SENT}` |
| F3 | TU | `TU {MYCALL}` |
| F4 | My call | `{MYCALL}` |
| F5 | His call | `{CALL}` |
| F6 | QSO B4 | `QSO B4 TU` |
| F7 | ? | `?` |
| F8 | AGN | `AGN` |

Editing pojedynczego klawisza: **Operating → Edit function key message → Fn**
or right klik on button Fn. Aby configure all keys in jednym
miejscu, select **Options → CW/RTTY function key messages...**. You can change
the label and shared CW/RTTY text for each Fn; supported macros are listed
ponizej. Przywrocenie domyslnych tekstow is available in window configuration.
Wiadomosci are saved in ustawieniach application.

Makra:

| Makro | Wartosc |
|---|---|
| `{CALL}` | Znak with aktywnego panelu QSO. |
| `{MYCALL}` | Znak station (log). |
| `{OPERATOR}` | Nazwa operator with ustawien station. |
| `{WPM}` | Aktualna speed keyera. |
| `{SERIAL}`, `{NR}` | Nastepny number serial contestu, with with szerokosci fields. |
| `{SENT}` | Pelna exchange sent (np. `599 013`). |
| `{NAZWA_POLA}` | Wartosc fields exchange nadawanej, np. `{SERIAL}`, `{REPORT}`, `{ZONE}`. |

Conditional fields follow the contest definition. If station CTY data is
required but unavailable, messages using those fields are not sent.

These F1–F8 messages are sent in CW or RTTY using the active entry context.
`Esc` przerywa nadawanie natychmiast i czysci queue.

### Experimental native RTTY receive

Select **Radio → Enable native RTTY RX** and select
RTTY in entry A. The XY and RX text panels open on first use; subsequently
their saved visibility is restored. They can be reopened from **Window**.
Leaving RTTY stops reception while retaining the
text until it is cleared or the application closes. Panel placement and
visibility are retained across mode changes and application restarts;
**Window → Restore default layout** restores default visibility. Input errors
appear in the text panel.
After a temporary failure of an explicitly selected input, the application
retries approximately every two seconds, displays the error and warns that
text may be missing after reception resumes. It does not automatically retry
the default input, invalid settings, cleanup failures or a changed device
list. Check the settings and reselect the input if needed; alternatively,
toggle native RX off and on or leave and reselect RTTY.

Use **Radio → Native RTTY RX settings...** to select the input, 1-based
channel, sample rate and decoder parameters. GTTY Matched (Selective) always
runs; Matched Normal, Correlator, ML and codec2 can also be enabled, each
with its own text panel, reopenable from **Window**. They share the input and
sample rate; the XY display uses the primary decoder. Each additional engine's
**Configure...** button selects shared parameters or a separate decoder
profile. Profiles are retained when an engine is disabled. ML ignores ATC; codec2
uses its own frequency tracking regardless of the AFC switch and ignores ATC.
The codec2 option requires codec2 and libsamplerate at build time.
The default channel mixes the
first two channels or uses mono. Saving settings restarts active RX.
Explicit inputs are checked by index, name and host API; changes may require
reselection. Identical names within one host API cannot be distinguished and
are rejected. Name, host API and index are not a persistent physical identity:
verify the audio source after reconnecting a device. This receive-only feature
requires PortAudio. Native TX/PTT
is not available. Enabling native RX does **not** disable transmission
through configured GTTY. Physical audio input has not yet been verified;
additional decoders have only been tested with synthetic signals.

**Radio → Native RTTY AFSK TX settings...** only saves experimental settings
for a future transmitter: audio output and channel, sample rate, AFSK/Baudot
parameters, radio mode and PTT timing. Saving **does not enable transmission**
or change GTTY settings. A successful PortAudio enumeration is required;
unavailable or ambiguous outputs are rejected. Index, name and host API do
not permanently identify a physical device.

**Radio → Native RTTY FSK TX settings...** only saves settings for a future
transmitter: serial path, DTR/RTS or UART/TXD, DTR/RTS mark polarity,
Baudot parameters, radio mode and PTT timings. The line lateness limit
applies only to DTR/RTS; UART uses its own clock and rounds baud to an
integer. Saving does not open or verify the device or its wiring, and does
not change GTTY. Native TX remains unavailable. Opening a serial port can
change DTR and RTS: physically verify that neither controls PTT before any
future use. UART requires verified five-bit operation; the experimental
backend rejects `ftdi_sio`. These settings are not a hardware interlock or
a substitute for testing.

Each radio's CAT settings include **Enable experimental CAT PTT**, disabled
by default. Saving it does not transmit; the change applies on the next CAT
connection. It only permits CAT PTT requests from a future transmitter and is
not a hardware safety interlock. Native TX remains unavailable, and this
setting does not change GTTY transmission or PTT.

### GTTY — RTTY

Contest Logger integrates with the modified
[darvark/GTTY](https://github.com/darvark/GTTY) version through XML-RPC;
GTTY handles reception, audio/FSK and PTT separately.

1. Build and run the modified GTTY with both `gtty.get_contest_clicks` and
   `gtty.transmit_text`. Older builds with only the click interface cannot transmit.
   Skonfiguruj audio, radio i PTT, ustaw emisje RTTY and enable
   **Preferences → Integration → Enable XML-RPC server**. Domyslny address to
   `127.0.0.1:7362`. Ustaw in GTTY taki itself callsign station as in loggerze.
2. W loggerze select **Radio → GTTY RTTY interface…**, enable interfejs i podaj
   host and port. Status connections i state RX/TX are visible on bar state.
   XML-RPC not has uwierzytelniania: uzywaj local komputera or zaufanej,
   odizolowanej network. Nie wystawiaj portu to Internetu.
3. Otworz log RTTY in panelu A. Double-click callsign in window acceptance GTTY wpisuje go
   in Call, zastepujac poprzednia wartosc. Double-click slowa exchange after `599` or
   `5NN` wpisuje je in order to pierwszego pustego fields exchange in order
   definition contest, with pominieciem RST. Gdy all fields are zajete,
   zastepowane is last. Kliknij again, aby again wpisac this sama
   wartosc. Pojedyncze klikniecie works only in GTTY. Logger reads
   queue zdarzen co okolo sekunde, not state fields GTTY.
4. In RTTY, **F1–F8** expand the same messages as CW and send the resulting
   text to GTTY. GTTY starts transmission and returns to RX after sending.
   GTTY macros are not invoked; logging and serial numbers remain in the logger.
   GTTY rejects the request if TX or its buffer is busy. Acceptance does not
   confirm that the text was actually transmitted.

#### Radio connection and keying

**Oba programy not musza be polaczone through CAT.** Logger sends to GTTY
expanded text through XML-RPC; GTTY generuje sygnal RTTY
i steruje PTT. Logger not passes GTTY swojego connections CAT, frequency
nor polecen PTT. Osobne connection CAT loggera sluzy m.in. to odczytu
frequency i band. Mozliwe are trzy warianty:

| CAT loggera | CAT GTTY | Konfiguracja |
|---|---|---|
| Tak | Nie | Logger zajmuje port CAT. GTTY nadaje AFSK or FSK; PTT zapewnia osobny interfejs DTR/RTS or poprawnie skonfigurowany VOX. Tryb radio ustaw manually. |
| Nie | Tak | GTTY zajmuje port CAT i can sterowac PTT through CAT. W loggerze manually pilnuj band i mode; not receives on frequency with GTTY. |
| Tak | Tak | Oba programy lacza itself with jednym `rigctld`, which jako jedyny opens fizyczny port CAT. |

Bez CAT in zadnym programie also can pracowac through osobny PTT or VOX,
ale band i mode must kontrolowac manually. GTTY without CAT not przestawia
automatically trybu radio; its **Dial frequency without rig** ustaw zgodnie
with radiem. Logger without CAT not saves rzeczywistej frequency with GTTY:
at eksporcie Cabrillo QSO without frequency receives dolna granice band.

Przyklad wspoldzielenia CAT i PTT through CAT on Linuksie:

```text
Contest Logger -- XML-RPC :7362 --> GTTY -- audio/FSK --> TRX
       |                              |
       +------ CAT through rigctld -----+------ port CAT --> TRX
                                      +------ PTT through rigctld --> TRX
```

1. Zamknij bezposrednie connections CAT obu programow. Uruchom `rigctld`
   with modelem Hamlib, portem i predkoscia wlasciwymi for radio. Przyklad
   for IC-7300, PTT komenda CAT i portu `/dev/ttyUSB0`:

   ```sh
   rigctld -m 3073 -r /dev/ttyUSB0 -s 19200 -P RIG -T 127.0.0.1 -t 4532
   ```

   Model, urzadzenie, speed i metoda PTT musza odpowiadac rzeczywistemu
   radiu i ustawieniom Hamlib; not kazde radio obsluguje PTT through CAT.
   `rigctld` must dzialac podczas operation. Nie wystawiaj its portu to Internetu.
2. W loggerze in **Radio → Radio A CAT settings…** ustaw backend `Hamlib`,
   model `2`, transport `TCP / rigctld`, host `127.0.0.1`, port `4532`
   i select **Save & connect**. Potwierdz odczyt frequency.
3. W GTTY in **Preferences → Rig** enable **Enable rig control**, select
   `Hamlib NET rigctl (2)`, **Device** `127.0.0.1:4532`, **PTT method**
   `CAT command` i pozostaw **PTT serial device** empty. W
   **Preferences → Transmit** enable **Key PTT through the rig**.
   Przy NET rigctl rzeczywista metode PTT ustala configuration `rigctld`,
   not samo setting in kliencie GTTY.
4. Podlacz audio odbiorcze TRX to wejscia wybranego in **Preferences → Audio**
   GTTY. For AFSK connect also output audio to wejscia DATA/USB radio, select
   **AFSK (audio)** and appropriate for radio mode DATA or SSB, a not its
   hardware mode FSK/RTTY. Zacznij from niskiego **AFSK level**.
   For prawdziwego FSK select odpowiednia metode **FSK via serial UART TXD**,
   **DTR** or **RTS**, ustaw **FSK serial device**, connect appropriate interfejs
   to wejscia FSK i ustaw radio in mode FSK/RTTY. FSK i PTT are odrebnymi
   sygnalami; dobierz okablowanie, polaryzacje i porty to radio.
   Port UART FSK not can simultaneously be portem CAT.
5. W GTTY ustaw modem `RTTY`. W loggerze select `RTTY` in field **Mode**
   panelu A, nawet jesli radio for AFSK operates in DATA/SSB. Zmiana trybu radio
   odczytana through CAT can again change field **Mode** loggera.
   Aby uniknac zbednego przelaczania, can ustawic in GTTY **Rig mode on TX**
   on `(leave)` i manually utrzymywac appropriate mode radio for RX i TX.
   Sprawdzaj **Mode** przed nadawaniem i zapisem.
6. Configure F1–F8 messages in the logger. Najpierw check odbior,
   a potem PTT i nadawany sygnal on sztucznym
   obciazeniu at malej mocy. Sprawdz also powrot to RX i abort.

Alternatywnie osobny port PTT can podac in GTTY jako **PTT serial device**
i select **Serial DTR** or **Serial RTS**. GTTY steruje wtedy ta linia
bezposrednio, also without CAT i independently from **Key PTT through the rig**;
not przypisuj this samej linii simultaneously to FSK i PTT. Otwarcie portu can
chwilowo aktywowac DTR/RTS i PTT. For VOX select `None (VOX)`, disable
**Key PTT through the rig** i configure VOX in radiu. Wiecej szczegolow:
[GTTY: Rig control](https://github.com/darvark/GTTY/blob/a84ea0cbd613adf83b054cd99180c6865fedcd2b/docs/rig-control.md)
i [Transmitting](https://github.com/darvark/GTTY/blob/a84ea0cbd613adf83b054cd99180c6865fedcd2b/docs/transmitting.md).

**Ograniczenia:** klasyfikacja is heurystyczna: to trzech slow after `599` or
`5NN` in this same row is traktowanych jako exchange, also when text
can przypominac callsign. W razie pomylki correct wpis manually; report odbierany
not is przekazywany. Stan sprzed connections not is kopiowany. GTTY preserves
256 zdarzen; restart, przepelnienie or utrata connections powoduje pominiecie
niepewnych zdarzen i warning. Sprawdz formularz after ostrzezeniu and przed
zapisem QSO. Dwukliki poza lokalnym RTTY in panelu A are ignorowane. Zwykla version
GTTY not obsluguje this interfejsu; in takim przypadku logger zglasza missing
interfejsu klikniec i not uruchamia makr.

Sterowanie TX is ograniczone to lokalnej operation SO1R on radiu A, without OTRSP,
log sieciowego i numerow rezerwowanych through server. Nie has koordynacji band
for RTTY; not run independently GTTY nor innego nadajnika on this same
torze. `Esc` in RTTY or **Radio → Abort GTTY transmission** sends zadanie
przerwania. Blad or timeout oznacza unknown state TX — zatrzymaj nadajnik
bezposrednio in GTTY i check PTT. Zmiana ustawien, closing loggera nor
utrata network not guarantees wylaczenia nadajnika. Najpierw check konfiguracje
without podlaczonego toru RF. Integracje sprawdzono automatically with symulatorem
XML-RPC, not with fizycznym radiem nor dzialajaca instalacja GTTY.

### Run/S&P, ESM i Auto CQ

- Tryb **Run** or **Search & Pounce (S&P)** can change in menu
  **Operating** or on bar toolbar; wybor is remembered.
  Przy polaczonym CAT odstrojenie VFO o more niz 3 kHz from frequency
  with chwili wlaczenia RUN automatically przelacza mode on S&P i disables Auto CQ.
  Liczy itself also przestrajanie malymi krokami; exactly 3 kHz not przelacza
  trybu. Ponowne wlaczenie RUN or connection CAT ustala new punkt odniesienia.
- **Enter Sends Message (ESM)** works, when is wlaczone in menu **Operating**,
  a active panel operates mode CW. **Operating → Configure ESM messages...**
  sets osobne sekwencje per contest; kazda niepusta line is separate
  message. Domyslnie used are tresci F5 (His call) i F3 (TU). Enter in
  field Call sends sekwencje Call i przechodzi to pierwszego fields exchange.
  Enter in field exchange saves QSO; sekwencja after zapisie is wysylana only
  after udanym logowaniu. Przy wylaczonym ESM Enter saves QSO standardowo.
- **Auto CQ (F1 repeat)** is jawnie uruchamiane with menu **Operating**.
  Dziala exclusively in trybie Run, mode CW, at empty field Call i gotowym
  keyerze przypisanym to wybranego radio. Wysyla F1, a nastepne CQ kolejkuje
  after zakonczeniu nadawania i 5 sekundach przerwy. Wylacza itself after przejsciu to
  S&P, zmianie mode with CW, wpisaniu callsign, przerwaniu transmisji or utracie
  connections keyera.

## 10. Support date

Menu **File → Support date**:

| Polecenie | Dzialanie |
|---|---|
| Call history file… | Import CSV/TXT call history (suggestions exchange, Check partial). You can wczytac many files. |
| Master callsign list from file… | Lista callsigns (`MASTER.SCP`/`MASTER.CPY`, one callsign on linie). |
| Download/update Master.SCP… | Pobiera current `MASTER.SCP` with `supercheckpartial.com` (with kontrola ETag — pobiera only when itself zmienil). |
| wl_cty.dat from file… | Import database prefiksow CTY. |
| Download/update wl_cty.dat… | Pobiera `https://www.country-files.com/cty/wl_cty.dat`. |

CTY sluzy to wyswietlania kraju i stref CQ/ITU and rozwiazywania multipliers
DXCC/stref/kontynentow.

**Contest → Rescore contest…** recalculates points all QSO in biezacym
lokalnym log wedlug aktualnej definition contest, chronologically uwzgledniajac
duplicates i multipliers. Dotychczasowe points become zastapione after potwierdzeniu.
Jesli rules wymagaja data geograficznych, zaladuj current `wl_cty.dat`;
missing rozpoznania potrzebnego callsign or strefy blokuje przeliczenie. Operacja
not is dostepna for logow synchronizowanych nor udostepnianych through server.

## 11. Cabrillo 3.0 and ADIF export

### Importing ADIF/Cabrillo

**File → Importing ADIF/Cabrillo…** reads pliki `.adi`, `.adif`, `.log`,
`.cbr` i `.cabrillo` (format is rozpoznawany after tresci).

1. Wskaz file i select **Current log** or **Create a new log…**.
2. Przy creating log select appropriate contest, callsign i nazwe. Jesli identyfikator
   contest with file pasuje to zainstalowanej definition, is wybierany automatically.
3. Sprawdz summary liczby importowanych i pomijanych QSO, nastepnie potwierdz.

Wymagana is definition contest log docelowego. Time QSO is interpretowany
jako UTC. Znak station in rekordzie must odpowiadac znakowi log; jesli ADIF
go not contains, used is callsign docelowego log. Emisje Cabrillo `PH`, `RY`
i `DG` are mapowane on `SSB`, `RTTY` i `DATA`.

Identyczne rekordy (this itself time, callsign korespondenta, band i mode) are
pomijane zarowno in file, as i wzgledem istniejacego log. Other duple wedlug
rules contest are retained with zerowa punktacja. Punkty are recalculated wedlug
definition log docelowego, a nadane numery serial are retained.

ADIF obsluguje fields `RST_SENT`/`RST_RCVD`, `STX`/`SRX`,
`STX_STRING`/`SRX_STRING` and standardowe fields exchange (np. `CQZ`, `STATE`,
`ARRL_SECT`, `GRIDSQUARE`). Tekst exchange is mapowany wedlug order fields
in definition contest; works also save `name=wartosc` eksportowany through aplikacje.
Cabrillo obsluguje wiersze `QSO:` with wymiana wlasciwa for wybranej definition
i opcjonalnym koncowym number nadajnika. Niejednoznaczny layout or missing
wymaganej exchange powoduje jawny error, without zgadywania data.

Blad rekordu or zapisu przerywa entire import — not pozostawia czesci QSO nor
pustego new log. Anulowanie potwierdzenia also niczego not saves.
Import to log synchronizowanego uses ze zwyklej queue outbox;
station with dostepem only to odczytu not can importowac.

### Export

**File → Export Cabrillo…** i **File → Export ADIF…** waliduja log (callsigns, time
UTC, band/frequency, emisje, duplicates, fields exchange) przed zapisem. Przy
bledzie istniejacy file not is nadpisywany; save odbywa itself atomowo through
file tymczasowy.

Przy eksporcie Cabrillo can zaznaczyc **Prepare for manual submission to Super Check Partial**
(domyslnie wylaczone). Aplikacja not sends log automatically: SCP not udostepnia
publicznej specyfikacji API to zglaszania logow. After potwierdzeniu zakresu data
i zapisaniu file aplikacja wyswietli guide recznego wyslania go jako
zalacznika `.log` on `logs@supercheckpartial.com` (without ZIP-a). Plik Cabrillo
contains full data QSO; SCP informuje, that stores only callsigns korespondentow,
not szczegoly QSO, a przeslane pliki staja itself its wlasnoscia.

### WAE QTC

Profile WAE CW, SSB i RTTY udostepniaja **Contest → Manage WAE QTC…**. Najpierw
zaloguj zwykle QSO with korespondentem. W window QTC select kierunek (nadanie or
odbior), number grupy i wpisz from 1 to 10 messages: time UTC `HHMM`, callsign and
number serial. Numer grupy is podpowiadany separately for each korespondenta
i kierunku; can save maximum 10 grup danego kierunku for partnera.
Osobne opcje **Receive WAE QTC…** i **Send WAE QTC…** otwierają formularz w
odpowiednim trybie. Podgląd makra tworzy tekst `QTC <grupa> <HHMM> <znak> <serial>`
i można go skopiować przyciskiem **Copy macro**.
Zapis updates partnerskie QSO in lokalnej database i trafia to queue
synchronization.

Export Cabrillo umieszcza row `QTC:` bezposrednio after partnerskim `QSO:`;
eksport ADIF stores transfer in field `APP_CONTESTLOGGER_QTC`. Liczba zapisanych
messages QTC zwieksza points log. Punktacja WAE not is yet pelna
implementacja regulaminu: multipliers jednostek WAE/DXCC zalezne from regionu station
not are modelowane, dlatego score zgloszony jako `CLAIMED-SCORE` can be
niekompletny i wymaga niezaleznego sprawdzenia.

### Contest Online ScoreBoard

W **Options → Online scoreboard settings…** can wlaczyc or wylaczyc publikowanie
with this stanowiska and podac callsign konta i password serwisu. Domyslnie wysylanie is
wylaczone. Haslo is stored in systemowym magazynie sekretow (on Linuksie
wymaga `secret-tool` i dzialajacego magazynu Secret Service); empty field hasla
pozostawia zapisane password without changes.
Wylaczenie publikowania stops wysylanie, ale not removes zapisanego hasla.

Aktualnie obslugiwane are CQ WW CW/SSB i CQ WPX CW/SSB. Wynik with open log
is wysylany through HTTPS co 5 minutes, a after bledzie proba is ponawiana after minucie.
Stan i errors are visible on bar state. Nieobslugiwane contest, nierozpoznane
multipliers or nieobslugiwane categories not are sent. We wspolnym log enable
publikowanie only on jednym wyznaczonym stanowisku; client synchronizuje log
przed wyslaniem i wstrzymuje publikacje without connections. Wyslanie score online
not zastepuje zgloszenia log organizatorowi.

### N1MM UDP broadcast

**Options → N1MM UDP broadcast settings…** konfiguruje address IP i port odbiorcy
(domyslnie `12060`). Broadcast is jawnie disabled to momentu zaznaczenia
opcji wlaczenia. Gdy is active, kazde nowo zapisane QSO is sent jako
XML N1MM `contactinfo`; error local wyslania is zglaszany, ale QSO remains
zapisane. **File → Broadcast full log to N1MM UDP…** uruchamia separately
potwierdzana wysylke calego log, jednym datagramem on QSO.

UDP not confirms obecnosci odbiorcy nor dostarczenia messages. Sukces
wyslania with application not oznacza acceptance through zewnetrzne tool; at
wysylaniu duzego log datagramy are nadawane in order without potwierdzen.

### Cabrillo header field sources

| Field | Zrodlo |
|---|---|
| `CREATED-BY` | `Contest Logger <version>` |
| `CONTEST` | `cabrillo.contest` with definition YAML (np. `CQ-WPX-CW`), in przeciwnym razie identyfikator definition wielkimi literami |
| `CALLSIGN` | callsign log (*New log*) or callsign station |
| `LOCATION`, `CLUB`, `OPERATORS`, `SOAPBOX`, `CATEGORY-*` | wlasciwosci log (*New log* / *Log properties*) |
| `CATEGORY-BAND` (missing) | jedno band in QSO → to band, inaczej `ALL` |
| `CATEGORY-MODE` (missing) | jedna mode → `CW`/`SSB`/`RTTY`/`DIGI`, inaczej `MIXED` |
| `CATEGORY-POWER` (missing) | klasa mocy with *Operator and station* (`HIGH`/`LOW`/`QRP`) |
| `CATEGORY-ASSISTED`, `CATEGORY-TRANSMITTER`, `OPERATORS` (missing, `SINGLE-OP`) | `NON-ASSISTED`, `ONE`, callsign station |
| `GRID-LOCATOR`, `NAME`, `EMAIL`, `ADDRESS` (to 6 linii), `ADDRESS-CITY`, `ADDRESS-STATE-PROVINCE`, `ADDRESS-POSTALCODE`, `ADDRESS-COUNTRY` | *Options → Operator and station* |
| `CLAIMED-SCORE` | score policzony wedlug punktacji definition |

QSO are saved chronologically; QSO without frequency with CAT otrzymuja dolna
krawedz band (np. `1800` for 160 m). Emisje: USB/LSB/SSB → `PH`, RTTY → `RY`,
FT8/FT4/data → `DG`.

ADIF contains callsign, time, band, emisje, frequency (jesli zapisana) and
exchange nadana i odebrana.

### Operator and station window

![Operator and station](../docs/images/operator-station.png)

| Field | Klucz ustawien | Field Cabrillo |
|---|---|---|
| Station callsign | `station/callsign` | `CALLSIGN` (when log not has wlasnego callsign) |
| Operator name | `station/operatorName` | `NAME` |
| Grid locator | `station/grid` | `GRID-LOCATOR` |
| Power class | `station/powerClass` | `CATEGORY-POWER` (when missing in log) |
| E-mail | `station/email` | `EMAIL` |
| Address | `station/address` | `ADDRESS` |
| City | `station/city` | `ADDRESS-CITY` |
| State/province | `station/stateProvince` | `ADDRESS-STATE-PROVINCE` |
| Postal code | `station/postalCode` | `ADDRESS-POSTALCODE` |
| Country | `station/country` | `ADDRESS-COUNTRY` |

## 12. Copies zapasowe i recovery

- **File → Back up database…** — spojna kopia online with kontrola integralnosci.
- **File → Automatic backup settings…** pozwala wlaczyc/wylaczyc automatic
  copies, ustawic minimalny odstep (1–365 dni) i number zachowywanych najnowszych
  files (1–365). Domyslnie kopia powstaje codziennie i zachowywanych is 30
  files on log. Kopia is tworzona at opening file (also at startup
  application), when minal ustawiony odstep. Kazdy file has osobny directory kopii.
- **Contest → Restore previous YAML definition…** restores wybrana poprzednia
  version definition in directory szablonow; biezaca version is wczesniej zachowywana.
  Reguly already utworzonego log remain niezmienione.
- **File → Support date → Restore previous downloaded support date…** umozliwia
  rollback pobranego Master.SCP or wl_cty.dat. Pliki are validated przed zmiana.
- Poprzednie wersje definition are in `contests/versions/`, a pobranych data
  support in `support-date-versions/` in directory data application.
- Baza operates in trybie WAL with `synchronous=FULL`; at startup wykonywany is
  `quick_check`. Uszkodzona database not is after cichu zastepowana.
- Odtwarzanie (at closed programie):

  ```sh
  contest_logger --restore-backup ~/.local/share/ContestLogger/backups/<identyfikator-file>/automatic-2026-10-16.sqlite
  ```

  Odtwarzany is ostatnio open file log. Poprzednia database is zachowywana
  beside odtworzonej. Aby przeniesc log, close application przed kopiowaniem file
  or skorzystaj with kopii online, which not wymaga files WAL/SHM.

## 13. Menu — complete command list

| Menu | Polecenie | Skrot |
|---|---|---|
| **File** | New log… | `Ctrl+N` |
| | Open log… | `Ctrl+O` |
| | Log properties… | |
| | Export Cabrillo… | |
| | Export ADIF… | |
| | Importing ADIF/Cabrillo… | |
| | Broadcast full log to N1MM UDP… | |
| | Back up database… | |
| | Support date → Call history file… / Master callsign list from file… / Download/update Master.SCP… / wl_cty.dat from file… / Download/update wl_cty.dat… | |
| | Exit | `Ctrl+Q` |
| **Contest** | Import YAML definition… | |
| | Rescore contest… | |
| | Manage WAE QTC… (profile WAE) | |
| **Operating** | Wipe QSO entry | `Ctrl+W` |
| | Switch entry A/B | `Ctrl+Tab` |
| | Live CW input | `Ctrl+K` |
| | Increase / Decrease CW speed | `PageUp` / `PageDown` |
| | Run / Search & Pounce |
| | Enter Sends Message (ESM) |
| | Auto CQ (F1 repeat) |
| | Previous / Next bandmap spot | `Ctrl+Up` / `Ctrl+Down` |
| | Abort CW transmission | `Esc`, `Ctrl+Esc` |
| | Send F1 … F8 | `F1`–`F8` |
| | Edit function key message → F1…F8 | |
| **Radio** | Radio A / Radio B CAT settings… | |
| | Reconnect / Disconnect Radio A CAT, Radio B CAT | |
| | DX cluster… / Disconnect DX cluster | |
| | CW keyer… / Reconnect CW keyer / Disconnect CW keyer | |
| | GTTY RTTY interface… / Abort GTTY transmission | |
| | Enable native RTTY RX / Native RTTY RX settings... / Native RTTY AFSK TX settings... | |
| | Abort CW transmission | `Ctrl+Esc` (also `Esc` podczas nadawania) |
| **Options** | Operator and station… | |
| | N1MM UDP broadcast settings… | |
| | Online scoreboard settings… | |
| | Network operation… (Praca in network…) — wybor server/client | |
| | Start/stop network server… | |
| | Disconnect network | |
| | Network status and queue… | |
| | CW/RTTY function key messages… | |
| **Window** | Pokaz/hide kazde window tool; Restore default layout | |

### Network operation — server and clients

Na each station otworz log this samego typu, with identyczna definicja contest
YAML. Wybierz **Opcje → Praca in network... / Options → Network operation...**,
a nastepnie role **Server / Serwer** or **Client / Klient** i nazwe station.
Nazwa must be unikalna wsrod server i all its clients; wielkosc liter
i spacje on poczatku/end not odrozniaja nazw.

Serwer pyta o address nasluchu, port (domyslnie TCP 7443) i limit clients
(1–256). Udostepnia currently open log i saves in nim QSO clients.
Nie has osobnej database nor potrzeby tworzenia or importowania „central log”.

Klient podaje IP server i port. Uzywany is its obecnie open log;
after sprawdzeniu definition its UUID becomes powiazany with logiem server.
Nazwa log can be inna. Lokalne QSO are preserved i sent automatically.
Logu with historia synchronization with innym server not przepina itself automatically.
Zmiany, also edycje i usuniecia, are przekazywane on biezaco.

Panel **Network stations** i window statusu pokazuja server and clients.
**Disconnect network** disconnects client or stops server without kasowania
log i queue. Zmiana open log also stops operation in network.
Opcjonalny autostart dotyczy zapisanego, currently open log.

Polaczenie uses zwyklego TCP: without TLS, certyfikatow, tokenow i logowania.
Uzywaj exclusively trusted network LAN; not wystawiaj portu in Internecie
i not wspoldziel file SQLite between komputerami.

### Network status and connected stations

Otworz **Options → Network status and queue...**. Oprocz local state
connections, revision, queue i rezerwacji numerow window shows connected
stacje wybranego log: nazwe komputera (**Computer**), callsign station
(**Station callsign**), operator (**Operator**), reported band (**Band**),
emisje (**Mode**) i state **Connected**.
Wlasna station has oznaczenie **Connected (this station)**. Nazwa komputera
is pobierana with system, a callsign i operator with configuration **Operator and
station...** (callsign aktywnego log has pierwszenstwo). Zmiana tych ustawien
is przekazywana without ponownego laczenia.

**Sync now** uruchamia oproznianie outboxa i download brakujacych revision.
Wynik shows number wyslanych operacji, pobranych zdarzen, time and
informacje o bledach/konfliktach. **Check consistency** is oddzielnym,
only to odczytu audytem skrotow QSO for this samej revision. Wymaga pustej
queue; rozbieznosc is zglaszana, ale not powoduje automatycznej podmiany
data nor outboxa.

Opcjonalny dok **Window → Network stations** shows this sama biezaca list
in glownym window. Pasmo i mode pochodza with aktywnego panelu QSO station;
wartosci are sent at zmianie and in heartbeat. **Stale** oznacza missing
aktualizacji through ponad 45 sekund, a **No radio date** — missing odebranego
state operation. Lista contains active sesje wybranego log, not historie
polaczen.

Sa to active, zarejestrowane sesje, a not historyczna list station.
UUID identyfikuje stacje in protokole, ale not confirms jej tozsamosci i not
is displayed in table. For pustego description or starszego client/server without
obslugi opisow displayed is **Not provided**, not UUID. Nazwa, callsign i
operator are deklarowane through client, niezweryfikowane through server i sluza
exclusively to description sesji.

Lista is refreshed after otwarciu, co 5 sekund, after zmianie state connections
and przyciskiem **Refresh**. W biezacym trybie kazda polaczona station has
odczyt i save. GUI Host uses with local
server, jesli Client not is connected with wybranym logiem. After rozlaczeniu
without aktywnego Hosta table is czyszczona with message o niedostepnosci,
a error pobrania is shown above tabela. For log without active sesji
pokazywana is count 0.

### CW transmission coordination

W trybie sieciowym przed wyslaniem CW logger zada from server wylacznej zgody
on wybrane band. Gdy band is zajete, message wskazuje blokujaca stacje.
Zgoda dotyczy all logow obslugiwanych through this server i is odnawiana
in time operation queue CW. Nieustawione band, missing connections or older server
without obslugi koordynacji blokuja new nadawanie CW. Praca lokalna without network
remains without changes.

After utracie lacznosci current message can itself dokonczyc, ale oczekujaca
queue is anulowana. Zmiana band or mode in panelu powiazanym with kolejka
also anuluje oczekujace messages. Serwer utrzymuje blokade through
10 sekund after wykryciu rozlaczenia; without odnawiania wygasa ona after 10 sekundach.
After kazdym startup server wstrzymuje new zgody on 10 sekund. Przed
uruchomieniem operation sieciowej should zakonczyc lokalna queue CW. Jawne
wybranie **Disconnect network** przelacza stacje to operation lokalnej, in which
zgoda server not is required; not uzywaj this to obchodzenia blokady.

**To not is hardware interlock.** Manual PTT, inne programy i starsi clients
can nadawac without zgody; zaktualizuj all stacje. Przy keyerze without
potwierdzenia konca TX logger szacuje zakonczenie, therefore blokada can zostac
zwolniona zbyt wczesnie. After awarii nadawanie can trwac dluzej niz 10 sekund
i nalozyc itself on inna stacje. Operator odpowiada za rzeczywisty state radio
i zgodnosc wybranego band with frequency nadajnika.

## 14. Keyboard shortcuts

### Global shortcuts (main window)

| Skrot | Dzialanie |
|---|---|
| `Ctrl+N` | New log |
| `Ctrl+O` | Otworz log |
| `Alt+O` | Ustaw callsign current operator, independently from callsign station |
| `Ctrl+Q` | Zakoncz application |
| `F1`–`F8` | Shared CW or RTTY message via GTTY |
| `Ctrl+K` | Otworz window nadawania CW on biezaco |
| `PageUp` / `PageDown` | Zwieksz / zmniejsz speed CW o 1 WPM (5–80) |
| `Esc` | Przerwij GTTY in RTTY or CW; in bezczynnym window CW schowaj je |
| `Ctrl+Esc` | Przerwij CW and wyslij zadanie przerwania to wlaczonego GTTY |
| `Ctrl+W` | Wyczysc active panel QSO |
| `Ctrl+Tab` | Przelacz panel QSO A/B (SO2V/SO2R) |
| `Ctrl+Up` / `Ctrl+Down` | Poprzedni / next spot in bandmapie |

### In the QSO panel

| Klawisz | Dzialanie |
|---|---|
| `Enter` | Zapisz QSO; with ESM in CW: Call sends F5 i przechodzi to exchange, Enter in wymianie saves QSO i after sukcesie sends F3 |
| `Spacja` | Nastepne field exchange odbieranej; after ostatnim — powrot to Call |
| `Tab` / `Shift+Tab` | Standardowe navigation between polami (Qt) |

### In the bandmap and Cluster window

| Klawisz / mysz | Dzialanie |
|---|---|
| `Up` / `Down` | Wybor spot |
| `Enter` | Enter callsign spot i nastroj radio |
| Double-click | jw. |

### Other

| Miejsce | Klawisz / mysz | Dzialanie |
|---|---|---|
| Okno CW, field tekstu | `Enter` | Wyslij text |
| Log | Double-click | Editing a QSO |
| Bar F1–F8 | Right click | Edit the shared CW/RTTY message |

**Options → Operator callsign…** (`Alt+O`) pozwala szybko ustawic callsign operator,
np. at operation below znakiem klubowym. Znak is remembered on this instancji
application i displayed beside callsign station. Jest used through makro `{OPERATOR}`,
N1MM UDP i identyfikacje client sieciowego. Nie changes callsign station, data
kontaktowych Cabrillo nor wlasciwosci `OPERATORS` log. Puste field removes osobny
callsign i restores dotychczasowe uzycie name operator with ustawien station.
| Check partial | Klik | Wstaw callsign to fields Call |

## 15. Configuration options (QSettings)

Wszystkie options are ustawiane with poziomu okien application; table sluzy jako
odniesienie (np. to kopiowania configuration between komputerami).

### Station — `station/*`

`callsign`, `operatorName`, `grid`, `powerClass`, `email`, `address`, `city`,
`stateProvince`, `postalCode`, `country` — patrz [rozdzial 11](#window-operator-and-station).

### Operating — `operating/*`

| Klucz | Domyslnie | Znaczenie |
|---|---|---|
| `operating/runMode` | `0` (Run) | `0` = Run, `1` = Search & Pounce |
| `operating/esmEnabled` | `false` | Enables ESM for panels pracujacych mode CW |

### Radios — `radio/A/*`, `radio/B/*`

| Klucz | Typ | Domyslnie | Znaczenie |
|---|---|---|---|
| `backend` | int | `0` (Hamlib) | `0` = Hamlib, `1` = Mock |
| `transport` | int | `0` (Serial) | `0` = port szeregowy, `1` = TCP/rigctld |
| `modelId` | int | `1` | Model Hamlib |
| `devicePath` | string | — | Port szeregowy |
| `host`, `port` | string, int | `127.0.0.1`, `4532` | rigctld |
| `baudRate` | int | `9600` | Predkosc portu |
| `rtsState`, `dtrState` | int | `0` (`Unchanged`) | Linie szeregowe Hamlib: `0` = without changes, `1` = On, `2` = Off |
| `timeoutMs` | int | `3000` | Timeout connections Hamlib in milisekundach |
| `pollIntervalMs` | int | `1000` | Interwal odpytywania CAT in milisekundach |
| `autoConnect` | bool | `false` | Laczenie at startup |
| `radio/so2vEnabled` | bool | `false` | Stan przelacznika SO2V |

Starsze settings without grupy `A` (`radio/backend` itd.) are czytane for Radio A.

### CW keyer — `cw/*`

| Klucz | Domyslnie | Znaczenie |
|---|---|---|
| `cw/type` | `2` (Mock) | Provider: `0` = Hamlib, `1` = cwdaemon, `2` = Mock |
| `cw/radioIndex` | `0` | Radio CW (0 = A, 1 = B) |
| `cw/host`, `cw/port` | `127.0.0.1`, `6789` | cwdaemon / rigctld |
| `cw/wpm` | `25` | Predkosc |
| `cw/hamlib/modelId`, `transport`, `devicePath`, `baudRate`, `rtsState`, `dtrState`, `host`, `port` | as radio | Polaczenie Hamlib for CW |
| `cw/functionKeys/F1..F8/label`, `…/text` | table in rozdziale 9 | F1–F8 messages |

### GTTY — `gtty/*`

`enabled` (domyslnie `false`), `host` (`127.0.0.1`) i `port` (`7362`)
przechowuja lokalna konfiguracje XML-RPC.

### DX Cluster — `dxCluster/*`

`host`, `port` (`7300`), `callsign` (callsign station), `spotLifetimeMinutes`;
`connections` stores list hostow i is again laczona at startup.

### Interface — `ui/*`

| Klucz | Domyslnie | Znaczenie |
|---|---|---|
| `ui/language` | `en` | `en` = English, `pl` = Polski. Zmiana in **Options → Language** is stosowana from razu to napisow objetych katalogiem tlumaczen. |

### N1MM UDP — `n1mmUdp/*`

| Klucz | Domyslnie | Znaczenie |
|---|---|---|
| `n1mmUdp/enabled` | `false` | Jawne wlaczenie automatycznego broadcastu new QSO |
| `n1mmUdp/address` | `127.0.0.1` | Docelowy address IP |
| `n1mmUdp/port` | `12060` | Docelowy port UDP |

### New log — `newLog/*`

`lastContest`, `CLUB`, `LOCATION`, `CATEGORY-OPERATOR` (`SINGLE-OP`),
`CATEGORY-ASSISTED` (`NON-ASSISTED`), `CATEGORY-POWER` (`HIGH`),
`CATEGORY-STATION` (`FIXED`), `CATEGORY-TRANSMITTER` (`ONE`),
`CATEGORY-OVERLAY` i pozostale ostatnio uzyte categories.

### Wymiana sent

`contest/sentExchange/<id-contest>/<field>/vfo0` i `…/vfo1` — ostatnia wartosc
fields exchange nadawanej for danego kontekstu.

### Support date — `supportData/*`

| Klucz | Znaczenie |
|---|---|
| `callHistory`, `callHistoryFiles` | Ostatni file / list files call history |
| `masterCpy`, `masterCpyFiles` | Lista callsigns with file |
| `masterScpPath`, `masterScpEtag` | Pobrany `master.scp` i its ETag |
| `ctyDat` | Sciezka `wl_cty.dat` |

### Session and window

| Klucz | Znaczenie |
|---|---|
| `session/activeContestId` | Log otwierany at startup |
| `ui/mainWindowGeometry`, `ui/mainWindowStateV2` | Geometry i layout docks |

## 16. Configuration examples

### 16.1 Custom contest definition (YAML)

```yaml
schema_version: 1
id: sp-sprint-cw
name: SP Sprint CW (przyklad)
description: Wymiana RST + number + wojewodztwo.
bands: [80m, 40m]
modes: [CW]
cabrillo: {contest: SP-SPRINT-CW}
exchange:
  sent:
    - {name: report, label: RST, type: rst, default: "599"}
    - {name: serial, label: Nr, type: serial, generated: true, width: 3}
    - {name: province, label: Woj, type: enum, values: [B, C, D, F, G, K, L, M, O, P, R, S, T, U, W, Z]}
  received:
    - {name: report, label: RST, type: rst}
    - {name: serial, label: Nr, type: integer, min: 1, max: 9999}
    - {name: province, label: Woj, type: enum, values: [B, C, D, F, G, K, L, M, O, P, R, S, T, U, W, Z]}
scoring:
  qso_points: 1
  multipliers:
    - {type: exchange, field: province, per_band: true}
dupe_key: [callsign, band]
```

Import: **Contest → Import YAML definition…** or button **Import YAML…**
in window *New log*. Pelny description kluczy: [CONTEST_DEFINITIONS.md](./CONTEST_DEFINITIONS.md).

### 16.2 Radio through a serial port (Hamlib)

Okno *Radio A CAT settings*: Backend `Hamlib`, model np. `3073` (IC-7300),
Transport `Serial port`, Serial device `/dev/ttyUSB0` (Windows: `COM3`),
Baud rate `19200`, zaznaczone *Connect automatically at startup*.
Na Linuksie uzytkownik must nalezec to grupy `dialout`.

### 16.3 Radio through rigctld (sharing with other applications)

```sh
rigctld -m 3073 -r /dev/ttyUSB0 -s 19200 -T 127.0.0.1 -t 4532
```

W programie: Backend `Hamlib`, model `2` (NET rigctl), Transport
`TCP / rigctld`, Host `127.0.0.1`, TCP port `4532`. Ten itself `rigctld` can be
uzyty through keyer CW typu Hamlib.

### 16.4 cwdaemon keyer

```sh
cwdaemon -d ttyUSB1 -p 6789 -s 28
```

W programie (**Radio → CW keyer…**): Provider `cwdaemon`, Host `127.0.0.1`,
UDP port `6789`, Speed `28`.

### 16.5 DX cluster

Host np. `dxc.example.org` (dowolny server DX Spider/AR-Cluster), port
`7300`, callsign `SN6U`.

### 16.6 Call-history file

```text
CALL,NAME,QTH,ZONE,EXCHANGE
SP5ZZ,ADAM,WARSZAWA,15,
DL1ABC,HANS,BERLIN,14,
K3LR,TIM,PA,5,
```

Bez header: wiersze rozdzielone spacjami in order `CALL NAME QTH EXCHANGE`.
Rozpoznawane columns: `CALL`/`CALLSIGN`, `NAME`, `QTH`, `STATE`, `GRID`,
`SECTION`, `SERIAL`, `REPORT`, `EXCHANGE` and name fields exchange.

### 16.7 INI settings example (`…/config/ContestLogger/ContestLogger.ini`)

```ini
[station]
callsign=SN6U
operatorName=Jan Kowalski
grid=JO81
powerClass=LOW
email=sn6u@example.com
city=Wroclaw
country=Poland

[radio]
A\backend=0
A\transport=1
A\modelId=2
A\host=127.0.0.1
A\port=4532
A\autoConnect=true

[cw]
type=1
host=127.0.0.1
port=6789
wpm=28
functionKeys\F1\label=CQ
functionKeys\F1\text=CQ TEST {MYCALL} {MYCALL} TEST

[dxCluster]
host=dxc.example.org
port=7300
callsign=SN6U
```

Edytuj file only at closed programie. Wartosci `cw/type`: `0` = Hamlib,
`1` = cwdaemon, `2` = Mock; `radio/A/backend`: `0` = Hamlib, `1` = Mock;
`radio/A/transport`: `0` = port szeregowy, `1` = TCP. Zalecane is ustawianie
through window configuration.

### 16.8 Cabrillo header example

For log with window *New log* (CQ WPX CW, SINGLE-OP, LOW) i ustawien as wyzej:

```text
START-OF-LOG: 3.0
CREATED-BY: Contest Logger 0.2.0
CONTEST: CQ-WPX-CW
CALLSIGN: SN6U
CATEGORY-OPERATOR: SINGLE-OP
CATEGORY-ASSISTED: NON-ASSISTED
CATEGORY-BAND: ALL
CATEGORY-MODE: CW
CATEGORY-POWER: LOW
CATEGORY-STATION: FIXED
CATEGORY-TRANSMITTER: ONE
GRID-LOCATOR: JO81
CLAIMED-SCORE: 144
CLUB: SP DX CLUB
NAME: Jan Kowalski
EMAIL: sn6u@example.com
ADDRESS-CITY: Wroclaw
ADDRESS-COUNTRY: Poland
OPERATORS: SN6U
QSO: 14012 CW 2026-10-16 0223 SN6U 599 001 K3LR 599 23
...
END-OF-LOG:
```

## 17. Limitations and unimplemented features

### Contest rules

- Built-in definicje to **profile startowe**, not certyfikowane implementacje
  regulaminow. Definitions YAML obsluguja warunkowe fields exchange odbieranej
  (`required_when`), warunkowe fields exchange nadawanej zalezne from lokalizacji
  station (`when`) and uporzadkowane rules punktacji QSO
  (`qso_point_rules`). Reguly punktacji can uwzgledniac band, emisje,
  odebrana exchange i metadane CTY; pierwsza pasujaca regula wygrywa.
- Dostepne typy multipliers to `exchange`, `exchange_prefix`, `prefix`, `dxcc`
  i `country`. Reguly punktacji i multipliers can be warunkowe; `wl_cty.dat`
  dostarcza metadane geograficzne, a `multiplier_band_weights` pozwala ustawic
  wage mnoznika zaleznie from band.
  Mnozniki DXCC/kraju and warunki geograficzne wymagaja zaladowanego
  `wl_cty.dat`; without data CTY wartosc mnoznika can pozostac nierozwiazana.
  Prefiks WPX is wyznaczany regula application, ktora should verify for
  callsigns portable.
- EU DX (`eudx.yaml`) not has ustawionego identyfikatora Cabrillo — eksport
  uzyje `EUDX`; check wymagania organizatora.
- Kategorie Cabrillo specyficzne for contest and zasady wysylki log should
  sprawdzic przed wyslaniem.

### Log and editing

- Field wyszukiwania log dopasowuje fragment callsign or exchange. Filtry band,
  mode i waznosci can laczyc with wyszukiwaniem; default view remains
  chronological. Wyniki are liczone for calego aktywnego log, ale table
  renderuje maximum 1000 najnowszych dopasowan.
- Podpowiedzi in field Call dopasowuja prefiks callsign with Master.SCP/MASTER.CPY,
  call history i current log; wybrana sugestia is wstawiana jawnie,
  without automatycznego zastepowania entered tekstu.
- Usuniecie QSO with potwierdzeniem i cofniecie lokalnej zmiany are available;
  limitations undo opisano in sekcji audytu QSO.
- Brak wydruku i statystyk graficznych. Okno *DX Cluster announcements*
  stores maks. 500 last announcements.
- Synchronizacja central log is wdrozona, ale niezatwierdzona to
  operation in contest: remain full tests awaryjne, proba odzyskiwania
  in srodowisku docelowym i pilotaz 2–3 station. Szczegoly in
  [Siec.md](../Siec.md) i [TODO.md](../TODO.md).
- ESM has celowo podstawowa regule: CW Call/Enter sends F5 i przechodzi to
  exchange, a Enter after wymianie saves QSO i after sukcesie uruchamia sekwencje
  messages skonfigurowana per contest. Same sekwencje ESM not are warunkowane
  polami exchange.

### Radio, SO2V, and SO2R

- CAT przetestowano on Hamlib Dummy i `rigctld`; tests on different modelach
  radio i platformach not zostaly yet przeprowadzone.
- Paczka Windows (CI) is budowana **without Hamlib** — on Windows available is
  only backend Mock, chyba that zbudujesz application with wlasnym Hamlib.
- SO2V: trasowanie TX/keyera not was zweryfikowane on sprzecie (Hamlib CW
  passes jawnie VFO A/B; TX podaza za fokusem RX i header panelu oznacza
  active tor `◀ TX`. Wiadomosci preserve docelowy VFO also in kolejce.
  cwdaemon not obsluguje wyboru VFO, therefore nadawanie on VFO B is blokowane.
  Zachowanie wymaga yet potwierdzenia on fizycznym radiu/Hamlib.
- SO2R: opcjonalny sterownik OTRSP obsluguje wybor TX/RX, band, emisje i
  wyjscia AUX; operation wymaga weryfikacji with konkretnym kontrolerem. Nie has
  bezposredniego sterowania PTT, przelaczaniem audio nor rotatorem.
- Brak wlasnego sterowania PTT, DVK (messages glosowe) and messages FT8.
  Messages RTTY can be nadawane through zewnetrzne GTTY with ograniczeniami
  opisanymi in [sekcji GTTY](#gtty--rtty).
- Native RTTY receive and additional decoders are experimental;
  native RTTY transmission and MMTTY integration are not available.

#### RTTY and MMTTY

Integracja with MMTTY not is obecnie dostepna. Oficjalne materialy
[MMTTY Engine](https://hamsoft.ca/pages/programmers/mmtty-engine.php) opisuja
mode remote sterowany komunikatami okien Windows. Programista can rejestrowac
message `MMTTY`, wysylac polecenia to window MMTTY, a callsigns acceptance i nadawania
otrzymywac jako zdarzenia `TXM_CHAR`. Interfejs umozliwia also control
TX/RX. To podejscie wiaze integracje with Windows i cyklem zycia procesu MMTTY;
udokumentowany mode remote wymaga okresowej komunikacji with aplikacja
nadrzedna, in przeciwnym razie MMTTY can zakonczyc operation. Dokumentacja
Engine on stronie is datowana on 2003 r., dlatego zgodnosc with biezacymi
wersjami Windows/Engine wymaga praktycznej weryfikacji.

Materialy programistyczne udostepniaja [MMTTY Engine 1.68a](https://hamsoft.ca/pages/programmers/programmer-downloads.php)
with dokumentacja, przykladami i kodem, a separately also kontrolke ActiveX and
emulacje TNC. Przed uzyciem or redystrybucja skladnikow should zapoznac itself
with warunkami uzycia SDK. Samo udostepnienie application/SDK not confirms, that
can dolaczyc je to instalatora Contest Loggera.

Rozsadny first etap to proof of concept on Windows: uruchomic MMTTY,
zestawic kanal remote, wyswietlic odbierane callsigns, odroznic RX from TX and
pozwolic operatorowi jawnie wstawic text to fields QSO. Odbierany ciag not
powinien automatically create nor zatwierdzac QSO. Dopiero after weryfikacji
kierunku callsigns, PTT/TX, zamykania procesu i wspoldzielenia karty dzwiekowej
and portow COM can rozwazyc control nadawaniem tekstu. MMTTY i
Contest Logger can konkurowac o te same zasoby audio/COM; not should
zakladac ich bezpiecznego wspoldzielenia without test with konkretnym radiem i
konfiguracja.

Do time takiej integracji uzyj MMTTY separately i move received callsign and
exchange manually to formularza loggera; walidacja, duplicate-check i save QSO
remain in Contest Loggerze.

### Keyer CW

- Hamlib CW uses nieblokujacego odczytu PTT for backendow with ogolnym
  `wait_morse`; callbacki niestandardowe uzywaja szacowanego time. To
  zachowanie wymaga yet validation on fizycznych radiach.
- Brak obslugi WinKeyer.
- Dostepne macros CW: `{CALL}`, `{MYCALL}`, `{OPERATOR}`, `{WPM}`, `{SERIAL}`,
  `{NR}`, `{SENT}` i fields exchange nadawanej. Nie has yet macros zwiekszajacego
  number, np. `{NR}+1`.

### DX Cluster and bandmap

- Spots older niz 1 h not are pokazywane.
- Filtr continent wymaga aktualnego `wl_cty.dat`; unknown callsigns can wyswietlic
  through filter **Unknown**.

### Other

- Jezyk can select jako English or Polski in **Options → Language**; napisy
  objete katalogiem zmieniaja itself from razu, without restartu. Formularz QSO i connections
  remain active. Nieprzetlumaczone messages remain after angielsku.
- Brak window ustawien ogolnych — configuration rozproszona is after oknach
  in menu *Radio* i *Options*.
- Obsluga sprzetu (porty szeregowe, uspienie/wybudzenie system) wymaga validation
  on fizycznych konfiguracjach — patrz [TODO.md](../TODO.md).

## 18. Troubleshooting

| Symptom | Cause / solution |
|---|---|
| `This build does not include Hamlib support.` | Application zbudowany without Hamlib — uzyj Mock or przebuduj with `-DLOGGER_ENABLE_HAMLIB=ON`. |
| `TCP / rigctld transport requires Hamlib model 2 (NET rigctl).` | Przy transporcie TCP ustaw model `2`. |
| `Baud rate … is outside this radio's supported range` | Wybierz speed obslugiwana through model. |
| Header panelu shows **CAT STALE** | Brak odpowiedzi radio > 5 s — check kabel/port or `rigctld`. |
| F1–F8 nic not wysylaja | Sprawdz emisje i keyer CW or status/settings GTTY for RTTY; check message operator. |
| `SO2V requires one connected radio with two accessible VFOs…` | Radio niepodlaczone, has one VFO or wlaczone is SO2R. |
| `DX cluster settings required` | Podaj host i callsign. |
| Export rejected | Komunikat wskazuje QSO i field; correct je dwuklikiem in log. |
| Uszkodzona database at startup | Odtworz copy: `contest_logger --restore-backup <file>`. |

## 19. Regenerating screenshots

Zrzuty in `docs/images/` generuje tool `tools/doc_screenshots.cpp` on
data demonstracyjnych (tymczasowa database i settings, radio Mock):

```sh
cmake -S . -B build -DCONTEST_LOGGER_BUILD_DOC_TOOLS=ON
cmake --build build --target doc_screenshots
QT_QPA_PLATFORM=offscreen ./build/doc_screenshots docs/images
```
