# Contest Logger — dokumentacja użytkownika

Wersja dokumentu: 0.2.0 (zgodna z `project(VERSION 0.2.0)` w `CMakeLists.txt`).

Contest Logger to wieloplatformowy (Linux, Windows) logger zawodów
krótkofalarskich napisany w C++20/Qt 6. Układ okna i sposób pracy są wzorowane
na DXLog: centralne okno logu, panel wprowadzania QSO, klawisze F1–F8,
bandmapa, okna Check callsign / Check partial, statystyki i podsumowanie
wyniku. Dane przechowywane są w bazie SQLite, a reguły zawodów — w plikach YAML.

## Spis treści

1. [Instalacja i uruchomienie](#1-instalacja-i-uruchomienie)
2. [Pliki programu i ich położenie](#2-pliki-programu-i-ich-położenie)
3. [Szybki start](#3-szybki-start)
4. [Okno główne](#4-okno-główne)
5. [Nowy log i właściwości logu](#5-nowy-log-i-właściwości-logu)
6. [Wprowadzanie i edycja QSO](#6-wprowadzanie-i-edycja-qso)
7. [Radio (CAT), SO2V i SO2R](#7-radio-cat-so2v-i-so2r)
8. [DX cluster i bandmapa](#8-dx-cluster-i-bandmapa)
9. [Keyer CW i komunikaty F1–F8](#9-keyer-cw-i-komunikaty-f1f8)
10. [Dane pomocnicze (call history, Master.SCP, wl_cty.dat)](#10-dane-pomocnicze)
11. [Eksport Cabrillo 3.0 i ADIF](#11-eksport-cabrillo-30-i-adif)
12. [Kopie zapasowe i odtwarzanie](#12-kopie-zapasowe-i-odtwarzanie)
13. [Menu — pełna lista poleceń](#13-menu--pełna-lista-poleceń)
14. [Skróty klawiszowe](#14-skróty-klawiszowe)
15. [Opcje konfiguracji (QSettings)](#15-opcje-konfiguracji-qsettings)
16. [Przykłady konfiguracji](#16-przykłady-konfiguracji)
17. [Ograniczenia i funkcje niezaimplementowane](#17-ograniczenia-i-funkcje-niezaimplementowane)
18. [Rozwiązywanie problemów](#18-rozwiązywanie-problemów)
19. [Regenerowanie zrzutów ekranu](#19-regenerowanie-zrzutów-ekranu)

Powiązane dokumenty:

- [Definicje_zawodow.md](./Definicje_zawodow.md) — pełny opis formatu
  definicji zawodów YAML,
- [Budowanie.md](./Budowanie.md) — budowanie, pakowanie, Hamlib,
  macierz testów sprzętowych,
- [Praca_sieciowa.md](./Praca_sieciowa.md) — instalacja i obsługa
  serwera synchronizacji w zaufanej sieci, firewall, backup i odzyskiwanie,
- [../Siec.md](../Siec.md) — protokół, stan implementacji
  i ograniczenia synchronizacji,
- [../TODO.md](../TODO.md) — lista zadań projektu.

**Pomoc → Podręcznik użytkownika** (**Help → User Guide**) otwiera tę
instrukcję bez połączenia z Internetem. Lista dokumentów zawiera również
[plan wyglądu paneli i macierz odbioru](Plan_implementacji.md).
Plan, lista funkcji i TODO są dołączone do aplikacji; odnośniki między nimi
działają także bez katalogu źródłowego.

---

## 1. Instalacja i uruchomienie

### Wymagania

- CMake ≥ 3.21, kompilator C++20 (GCC, Clang, MSVC 2022) i narzędzie budowania,
- Qt ≥ 6.2: Core, Widgets, Sql, Network, SerialPort, LinguistTools; Test dla testów,
- wtyczka Qt QSQLITE z SQLite obsługującą UPSERT (≥ 3.24.0),
- yaml-cpp ≥ 0.7,
- opcjonalnie Hamlib, zalecana ≥ 4.6.3 (sterowanie CAT i CW przez Hamlib).

Szczegóły i ograniczenia kontroli wersji: [wymagania i wersje](Budowanie.md#wymagania-i-wersje).

### Budowanie na Linuksie (Ubuntu)

```sh
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-serialport-dev qt6-tools-dev qt6-l10n-tools \
  libqt6sql6-sqlite libyaml-cpp-dev libhamlib-dev
cmake --preset release
cmake --build --preset release
./build/release/contest_logger
```

Testy buduj i uruchamiaj w osobnym katalogu Debug:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug --output-on-failure
```

Budowanie bez Hamlib: `-DLOGGER_ENABLE_HAMLIB=OFF`. Instrukcja dla Windows
(vcpkg, `windeployqt`) znajduje się w [Budowanie.md](./Budowanie.md).

### Opcje wiersza poleceń

| Opcja | Działanie |
|---|---|
| `--help`, `-h` | Wyświetla pomoc. |
| `--restore-backup <plik.sqlite>` | Odtwarza zweryfikowaną kopię bazy i kończy działanie (program musi być zamknięty). |

### Opcje CMake

| Opcja | Domyślnie | Znaczenie |
|---|---|---|
| `LOGGER_ENABLE_HAMLIB` | wykrywane | Włącza/wyłącza obsługę Hamlib. |
| `HAMLIB_INCLUDE_DIR`, `HAMLIB_LIBRARY` | — | Ręczne wskazanie Hamlib. |
| `BUILD_TESTING` | `ON` w Debug, `OFF` w Release | Buduje testy (`ctest`). |
| `CONTEST_LOGGER_BUILD_DOC_TOOLS` | `OFF` | Buduje narzędzie `doc_screenshots` do generowania zrzutów ekranu dokumentacji. |

## 2. Pliki programu i ich położenie

Program używa katalogu danych Qt (`QStandardPaths::GenericDataLocation`) i nazwy
aplikacji `ContestLogger`:

| Dane | Linux | Windows |
|---|---|---|
| Logi SQLite | pliki `.lcl` w wybranych lokalizacjach | jw. |
| Kopie automatyczne | `…/backups/<identyfikator-pliku>/automatic-RRRR-MM-DD.sqlite` | jw. |
| Pobrane `master.scp`, `wl_cty.dat` | katalog danych aplikacji | jw. |
| Ustawienia (QSettings, INI) | `…/config/ContestLogger/ContestLogger.ini` | jw. |
| Definicje zawodów YAML | `…/contests/*.yaml`, `…/contests/*.yml` | jw. |

Przy pierwszym uruchomieniu, również po instalacji pakietu, program tworzy
katalog danych, plik konfiguracji i podkatalog `contests`, ale nie zakłada logu. Dawne ustawienia
z `~/.config/ContestLogger/ContestLogger.conf` (Linux) lub rejestru
`HKEY_CURRENT_USER\Software\ContestLogger\ContestLogger` (Windows) są jednorazowo
kopiowane do nowego pliku INI. Oryginały pozostają bez zmian.

Nowy log zawiera kopie aktualnie używanych danych SCP, call history i CTY oraz
definicji zawodów. Import lub pobranie danych aktualizuje również kopię w otwartym
logu. Przy otwieraniu logu program używa wyłącznie danych z jego pliku, bez
odczytywania oryginalnych plików pomocniczych. Jeżeli nie zaimportowano jeszcze
SCP/CTY, nowy log nie zawiera tych opcjonalnych danych.

Wbudowane definicje zawodów (23 pliki z `contests/examples/`) są wkompilowane
w program i kopiowane do podkatalogu `contests`, jeśli ich brakuje. Istniejące
pliki nie są nadpisywane. Program odczytuje z tego katalogu pliki `.yaml` i `.yml`
przy starcie oraz otwieraniu **New log**. Można tam dopisać własne definicje
lub zmodyfikować istniejące. Nowe logi korzystają z definicji na dysku; zapisane
logi zachowują swoje reguły w bazie. Błędne pliki i powtórzone identyfikatory
są zgłaszane komunikatem. Obie opcje importu YAML zapisują definicję w tym
samym katalogu.

## 3. Szybki start

1. **Options → Operator and station…** — wpisz swój znak, imię, lokator, klasę
   mocy oraz dane kontaktowe do Cabrillo (e-mail, adres).
2. **Radio → Radio A CAT settings…** — skonfiguruj radio (Hamlib lub *Mock* do
   testów) i kliknij **Save & connect**.
3. **File → New log…** (`Ctrl+N`) — wybierz zawody z listy, sprawdź znak,
   kategorie Cabrillo i wymianę nadawaną, kliknij **Create log**.
4. Wpisz znak w polu **Call**, przejdź spacją do pól wymiany, zatwierdź
   `Enter`.
5. Po zawodach: **File → Export Cabrillo…** — nagłówek Cabrillo 3.0 zostanie
   wypełniony automatycznie.

## 4. Okno główne

![Okno główne](./images/main-window.png)

Elementy okna (od lewej, od góry):

| Element | Opis |
|---|---|
| Pasek narzędzi | **Log** — nazwa otwartego logu i przycisk **Open log…**; **Active radio** — Radio A/B; **Run / S&P** — tryb pracy; **SO2V (dual VFO)**, **SO2R (two radios)**. |
| Żółta linia statusu | Czas UTC, znak (i operator), nazwa logu, liczba QSO, punkty, mnożniki i wynik. |
| Okno logu (środek) | Kolumny `Nr, UTC, Band, Mode, kHz, Call, Snt, Rcv, Mult, Pts`. Nowe mnożniki oznaczone na czerwono. Dwuklik otwiera edycję QSO. |
| Panel wprowadzania QSO | Nagłówek z VFO/radiem, częstotliwością, pasmem, emisją i znacznikiem `◀ TX`; pola Band, Mode, Call, wymiana nadawana (Snt) i odbierana; znacznik `DUPE`/`NEW MULT`/`NEW`; przycisk **Log ↵**; przycisk **RX focus**. Aktywny panel ma czerwoną ramkę. |
| Linia komunikatów | Komunikaty dla operatora (dublety, błędy walidacji) — zamiast okien modalnych. |
| Pasek F1–F8 | Wspólne komunikaty CW i RTTY; edycja prawym klikiem. |
| Pasek stanu | Stacja, stan radia A/B (częstotliwości VFO), stan DX clustera. |

Okna narzędziowe (docki; można je przesuwać, odłączać i ukrywać w menu
**Window**):

| Okno | Zawartość |
|---|---|
| **Check callsign** | Siatka pasmo × emisja z zaznaczeniem, gdzie wpisany znak był już zrobiony; pod spodem stan („not in log”, dupe). |
| **Needed QSO / Mult** | Dla każdej kombinacji pasma i emisji pokazuje liczbę różnych aktualnych spotów będących nowym QSO oraz liczbę nowych mnożników. Kliknięcie wiersza ustawia filtry bandmapy. |
| **Check partial** | Znaki pasujące do fragmentu wpisanego znaku z Master.SCP/MASTER.CPY, call history i logu. Biały — nowy, zielony — zrobiony na innym paśmie/emisji, czerwony — dubel, pogrubiony — dokładne trafienie. Kliknięcie wstawia znak do pola Call. |
| **Contest info** | Opis aktywnej definicji: pasma, emisje, wymiana, punktacja, mnożniki, klucz dubli. |
| **Bandmap** | Spoty: filtr pasma (aktywne/wszystkie/konkretne), emisji i kontynentu, **New mult only**, sortowanie po częstotliwości, czasie lub azymucie, **Hide worked**. Spoty bez znanego azymutu trafiają na koniec sortowania azymutem. Powtórzone spoty są deduplikowane osobno dla znaku, pasma i emisji. Blacklista znaków stacji/spotterów działa przez zapisane ustawienie, ale nie ma obecnie edytora w interfejsie. Kolumny `kHz, Call, Age, Azimuth`. Szary — zrobiony. |
| **Rate** | QSO/h z ostatnich 10 i 100 QSO, liczba QSO z ostatnich 60 i 10 minut, suma QSO, prędkość CW oraz wykres liczby QSO w kolejnych 5-minutowych przedziałach ostatniej godziny. Zawiera też podsumowanie QSO/punktów/mnożników per pasmo i emisja. |
| **Summary** | Tabela per pasmo: QSO, punkty, mnożniki, średnia; wiersz TOTAL i **FINAL SCORE**. Przy kilku rodzajach mnożników każdy ma osobną kolumnę, np. CQ Zone i DXCC w CQ WW. Rozdzielone liczniki są też widoczne na górnym pasku i w podsumowaniach Rate. Wynik końcowy nadal korzysta z reguł zawodów. |
| **DX Cluster announcements** | Surowa, chronologiczna lista ogłoszeń clustera; dwuklik — przejście do spotu. |

**Window → Restore default layout** przywraca domyślny układ. Geometria okna
i układ docków zapisywane są przy zamknięciu programu.

Po wczytaniu logu punktacja jest odtwarzana z jego QSO. Zapis nowego QSO
chronologicznie na końcu logu aktualizuje punktację, duplikaty, mnożniki
i wiersz tabeli przyrostowo; tabela zachowuje maksymalnie 1000 najnowszych
rekordów. Edycja QSO, zmiana logu lub zapis wymagający innej kolejności
uruchamia ponowne odświeżenie stanu. Przy aktywnych filtrach tabela jest
odświeżana z uwzględnieniem filtrów.

### Indywidualny wygląd paneli — stan wdrożenia

Program wczytuje lokalne ustawienia kolorów i rozmiarów czcionek dla
16 paneli, niezależnie dla formularzy A/B i obu bandmap. Ustawienia
obowiązują również po dopisaniu QSO, odebraniu spotu i zmianie zawodów.
Nie są częścią pliku logu ani synchronizacji między stanowiskami.

Otwórz **Opcje → Wygląd okien...** (**Options → Window appearance...**)
lub wybierz **Wygląd okien...** z menu kontekstowego panelu/pola.
Menu pól zachowuje Kopiuj/Wklej, a menu tabeli logu operacje QSO.
Otwarte może być jedno okno edytora; kolejne wywołanie wybiera w nim
wskazany panel.

1. Wybierz panel z listy po lewej. Formularze A i B oraz bandmapy są osobne.
2. Wpisz kolor albo użyj **Wybierz...**. Paleta obsługuje przezroczystość
   i pokazuje zmiany na żywo; jej anulowanie odtwarza stan sprzed otwarcia.
3. Ustaw rozmiar tekstu **8–32 pkt**. Formularze mają osobne rozmiary
   znaku i wymiany nadawanej/odbieranej; rodzina czcionki jest zachowana.
4. Rozwiń **Zaawansowane**, aby zmienić kolory znaczeniowe i dodatkowe
   rozmiary właściwe dla panelu.
5. Zmiany są od razu widoczne w rzeczywistych panelach, ale jeszcze
   niezapisane. Można przechodzić między panelami bez utraty zmian.

| Przycisk | Działanie |
|---|---|
| **Zastosuj** | Zapisuje zmiany wszystkich paneli i pozostawia edytor otwarty. |
| **OK** | Zapisuje wszystkie zmiany i zamyka dopiero po sukcesie. |
| **Anuluj**, Escape, krzyżyk | Przywraca ostatni zatwierdzony stan, również po wcześniejszym Zastosuj. |
| **Domyślne** przy roli | Usuwa jej nadpisanie; powiązane role mogą dziedziczyć bazowe wartości panelu. |
| **Domyślne dla okna / wszystkich** | Resetuje podgląd wybranego panelu / wszystkich paneli, bez zmiany dokowania. Reset także można anulować. |

Błędny kolor jest oznaczony komunikatem i blokuje zapis oraz zmianę panelu
do czasu poprawienia lub resetu. Błąd zapisu pozostawia okno otwarte;
można ponowić próbę lub anulować zmiany. Zamknięcie programu anuluje
niezatwierdzony podgląd.

Preferencje są przechowywane w `QSettings`, np.
`ui/appearance/summary/background`, `ui/appearance/summary/foreground`,
`ui/appearance/summary/fontPointSize` oraz
`ui/appearance/entryA/callsignPointSize`. Rozmiary wynoszą 8–32 pt;
rodzina czcionki i oznaczenia znaczeniowe pozostają zachowane.
Brak klucza oznacza wartość domyślną lub dziedziczoną. Ręczne usunięcie
klucza poza programem działa przy następnym uruchomieniu. Nieprawidłowe
wpisy zapisanych preferencji są pomijane z komunikatem
na pasku stanu i w logu diagnostycznym.

Kolory znaczeniowe są niezależne od zwykłego tekstu. Przykładowe role
w `ui/appearance/<panel>/`:

| Panel | Role kolorów |
|---|---|
| `recentQsos` | `invalidForeground`, `multiplierForeground`, `selectionBackground`, `selectionForeground` |
| `checkPartial` | `dupeForeground`, `workedForeground` |
| `bandmapA`, `bandmapB` | `workedForeground`, `multiplierForeground`, `axisSelectedForeground` |
| `entryA`, `entryB` | `dupeForeground`, `dupeBackground`, `multiplierForeground`, `multiplierBackground`, `workedBandForeground` |
| `summary` | `currentBackground`, `currentForeground`, `totalBackground`, `totalForeground`, `resultBackground`, `resultForeground` |
| `greyline` | `ocean`, `land`, `night`, `home`, `target`, `path` |
| `rate` | `chartBackground`, `chartForeground`, `chartBar` |

Przy zmienionych kolorach program ostrzega o kontraście zwykłego tekstu
poniżej **4,5:1**, także dla pól, zaznaczenia i opisów osi/wykresu.
Uwzględnia przezroczystość tekstu i tła. Ostrzeżenie zawiera panel,
parę ról i zmierzony iloraz; trafia do logu i na 15 sekund na pasek stanu.
W edytorze pełna lista jest dostępna w osobnym przewijanym polu.
**Nie blokuje zapisu ani nie zmienia kolorów automatycznie.** Nie jest
to pełna kontrola wszystkich kombinacji kolorów znaczeniowych.

Nieważne QSO pozostają przekreślone, zaliczone spoty zachowują kursywę,
a DUPE/NEW MULT nadal mają oznaczenia tekstowe. Zaznaczenie używa własnej
pary kolorów również po przeniesieniu fokusu do formularza.

Przywrócenie układu docków odtwarza domyślne dokowanie i widoczność paneli,
ale nie usuwa preferencji wyglądu, również przy dużych fontach.
Zmiana pliku logu z otwartym edytorem zachowuje roboczy podgląd;
Anuluj przywraca ostatnio zatwierdzony wygląd także w nowym logu.
Ustawienia pozostają lokalne — tworzenie logu nie dołącza ich do pliku SQLite.
Przy dużych fontach formularze, panele i CW mogą otrzymać paski
przewijania; Summary pozwala przewijać również kolumny. Wiersze uwzględniają
większe fonty ról, np. nieważnego QSO, a pola i nagłówki dostosowują minima.
Sam podgląd koloru nie skaluje kolumn. Zmiany zachowują wpisany tekst,
kursor, zaznaczenie, fokus, przewinięcie i bieżący wynik.

Oś bandmapy dopasowuje podziałki i odstępy do fontu. Kliknięcie etykiety
wskazuje właśnie tę stację, również gdy kilka spotów ma tę samą
częstotliwość. Przy braku miejsca część etykiet może zostać pominięta;
można powiększyć panel lub przybliżyć oś kółkiem myszy. Podpis wykresu
Rate zawija się pod słupkami, bez nakładania na wykres.

Geometria ma testy automatyczne przy 8/32 pt i skali 100/150/200%,
również dla niezależnych paneli A/B w SO1R/SO2V/SO2R i osobnych kolumn
mnożników CQ WW/IARU.
Pełny odbiór na rzeczywistych ekranach Windows/Linux, także przy
przenoszeniu między monitorami o różnym DPI, nadal pozostaje do wykonania.
Integracja, tłumaczenia modułu i dokumentacja są ukończone. Wyniki testów
oraz pozostały ręczny odbiór opisuje [plan wyglądu okien](Plan_implementacji.md).

## 5. Nowy log i właściwości logu

**File → New log…** (`Ctrl+N`) otwiera okno wzorowane na DXLog. Wybór zawodów
(definicji YAML) odbywa się wyłącznie tutaj, przy zakładaniu logu:

![Okno New log](./images/new-log.png)

### Otwieranie istniejącego logu

**File → Open log…** (`Ctrl+O`, także przycisk na pasku narzędzi) otwiera
okno wyboru pliku `.lcl` z dysku. Można również otwierać dotychczasowe pliki
`.sqlite`. Każdy plik zawiera dokładnie jeden log w formacie SQLite.
Otwarty log jest zapamiętywany i wczytywany przy następnym uruchomieniu.
Zmiana pliku zatrzymuje aktywną pracę w sieci i Auto CQ. Plik już otwarty
przez inną instancję nie może zostać otwarty ponownie. Anulowanie wyboru albo
błąd pliku pozostawia dotychczasowy log otwarty.

Po **Create log** pojawia się okno **Save new log**: wskaż katalog i nazwę
pliku. Rozszerzenie `.lcl` jest dodawane automatycznie, a nazwa pliku bez
rozszerzenia zostaje nazwą logu. Istniejące pliki nie są nadpisywane.
Do nazwy nie jest dopisywana data; kolejne edycje zawodów można umieszczać
w osobnych katalogach lub nazywać samodzielnie.

Plik zawiera także ustawienia stacji i operatora, wymianę, kategorie Cabrillo,
makra CW/ESM i opcje pracy operatorskiej. Konfiguracja sprzętu, sieci,
języka i układu okien pozostaje lokalna.

Dawna wspólna baza nie jest usuwana ani automatycznie konwertowana. Do przeniesienia
starszych logów użyj eksportu ADIF/Cabrillo w poprzedniej wersji i importu
**Create a new log…** w nowej. Import tworzy niezależny plik; nie przenosi
historii audytu ani stanu synchronizacji starej bazy.

### Grupa *Contest*

- **Search contests…** — filtr listy (nazwa lub identyfikator).
- Lista zainstalowanych definicji zawodów; pod listą opis wybranej definicji
  (pasma, emisje, wymiana nadawana i odbierana).
- **Import YAML…** — import nowej definicji z pliku (patrz
  [Definicje_zawodow.md](./Definicje_zawodow.md)). Zaimportowana definicja
  pojawia się na liście i zostaje zaznaczona.

### Grupa *Station*

| Pole | Opis |
|---|---|
| Start date (UTC) | Data rozpoczęcia logu (domyślnie dziś, UTC). |
| Callsign | Znak używany w tym logu (wymagany, `A–Z 0–9 /`, maks. 20 znaków). Domyślnie znak z *Operator and station*. Zastępuje znak globalny, gdy log jest aktywny. |
| Operators | Lista operatorów (Cabrillo `OPERATORS`). Puste przy `SINGLE-OP` oznacza znak stacji. |
| Club | Klub (Cabrillo `CLUB`), zapamiętywany dla kolejnych logów. |
| Location | Cabrillo `LOCATION` (np. `DX`, sekcja ARRL, stan), zapamiętywane. |
| Soapbox | Cabrillo `SOAPBOX`. |
| Log name | Proponowana nazwa `ZNAK Zawody`, bez daty. Ostateczną nazwę określa plik wybrany w kolejnym oknie. Właściwości istniejącego logu nie zmieniają nazwy pliku. |

### Grupa *Category*

Wartości kategorii Cabrillo 3.0:

| Pole | Wartości |
|---|---|
| Operator | `SINGLE-OP`, `MULTI-OP`, `CHECKLOG` |
| Assisted | `NON-ASSISTED`, `ASSISTED` |
| Band | `ALL` oraz pasma z definicji zawodów |
| Mode | emisje definicji odwzorowane na `CW`, `SSB`, `RTTY`, `FM`, `DIGI`; przy kilku emisjach także `MIXED` |
| Power | `HIGH`, `LOW`, `QRP` |
| Station | `FIXED`, `PORTABLE`, `MOBILE`, `ROVER`, `ROVER-LIMITED`, `ROVER-UNLIMITED`, `EXPEDITION`, `HQ`, `SCHOOL`, `EXPLORER`, `DISTRIBUTED` |
| Transmitter | `ONE`, `TWO`, `LIMITED`, `UNLIMITED`, `SWL` (aktywne tylko dla `MULTI-OP`, w innych przypadkach `ONE`) |
| Time | puste, `6-HOURS`, `8-HOURS`, `12-HOURS`, `24-HOURS` |
| Overlay | puste, `CLASSIC`, `ROOKIE`, `TB-WIRES`, `YOUTH`, `NOVICE-TECH`, `OVER-50` |

Ostatnio użyte kategorie, klub, lokalizacja i zawody są zapamiętywane
(`newLog/*` w ustawieniach).

### Grupa *Sent exchange*

Pola wymiany nadawanej z definicji (np. strefa, DOK, moc). Pola generowane
automatycznie (RST, numer seryjny) są tylko opisane. Wartości są walidowane
według definicji — błędy blokują utworzenie logu.

### Właściwości logu

**File → Log properties…** edytuje te same dane dla aktywnego logu (bez
zmiany zawodów):

![Okno Log properties](./images/log-properties.png)

## 6. Wprowadzanie i edycja QSO

1. Wpisz znak w polu **Call** (zamieniany na wielkie litery). Na bieżąco
   aktualizują się *Check callsign*, *Check partial*, znacznik
   `DUPE`/`NEW MULT`/`NEW` i podpowiedzi z call history.
2. `Spacja` przechodzi: Call → kolejne pola wymiany odbieranej → z powrotem do
   Call (z zaznaczeniem tekstu).
3. `Enter` w polu Call lub w polach wymiany (albo przycisk **Log ↵**) zapisuje
  QSO. Dupe i błędy walidacji są wyświetlane w linii komunikatów, a kursor
  wraca do błędnego pola. Domyślnie dupe nie są zapisywane; **Operating → Allow
  logging duplicate QSOs** pozwala zachować je w logu z 0 punktami i bez nowego
  mnożnika. Opcja dotyczy także edycji QSO.
4. `Ctrl+W` czyści panel.

Pasmo i emisja ustawiane są automatycznie z CAT. Emisja z radia nadpisuje
formularz tylko wtedy, gdy zmieniła się w radiu — ręczny wybór nie jest
nadpisywany co sekundę. RST domyślnie: `59` dla fonii, `599` dla CW/emisji
cyfrowych. Wartości wymiany nadawanej są pamiętane osobno dla każdych zawodów
i każdego kontekstu (VFO A/B).

Numer seryjny jest generowany automatycznie, począwszy od `serial_start`
z definicji.

### Edycja QSO

Dwuklik w wierszu logu otwiera okno edycji:

![Edycja QSO](./images/edit-qso.png)

Można zmienić znak, czas UTC, pasmo, emisję (ograniczone do definicji),
częstotliwość w Hz oraz wymianę nadaną i odebraną. Przy zapisie dane są
walidowane, dublety sprawdzane z pominięciem edytowanego QSO, a punkty
i tekst wymiany przeliczane. Błędy wyświetlane są w oknie.

Kliknij prawym przyciskiem wiersz logu, aby oznaczyć QSO jako nieważne lub
przywrócić je do punktacji. Nieważne QSO pozostaje w historii i synchronizacji,
ale nie wpływa na punkty, mnożniki ani eksport. Przywrócenie jest walidowane
według reguł aktywnego contestu; QSO pozostające duplikatem może wymagać
włączenia opcji zapisywania duplikatów.

Polecenie **Operating → Undo last QSO change** (`Ctrl+Alt+Z`) cofa ostatnie
niecofnięte utworzenie, edycję, usunięcie lub zmianę ważności QSO w aktywnym
logu. Zmiana i jej cofnięcie pozostają w lokalnym audycie; cofnięcie zapisuje
nową wersję QSO i jest wysyłane przez zwykły outbox synchronizacji. Undo jest
dostępne dla zmian zapisanych po aktualizacji bazy do schematu 19. Nie cofa
zmian przychodzących z synchronizacji, które nie zostały wykonane przez lokalne
API zapisu QSO, ani nie rozwiązuje istniejących konfliktów synchronizacji.

## 7. Radio (CAT), SO2V i SO2R

**Radio → Radio A CAT settings…** / **Radio B CAT settings…**

![Konfiguracja CAT](./images/radio-cat.png)

| Pole | Opis |
|---|---|
Ustawienia są podzielone na karty **Connection** i **Advanced**. W części
połączenia wybierz backend, a dla Hamlib zachowano wybór **model ID** i
**transportu**. Transport szeregowy pokazuje port i prędkość; TCP pokazuje host
i port `rigctld`.

| Pole | Opis |
|---|---|
| Backend | `Hamlib` lub `Mock radio (testing)` (radio wirtualne: VFO A 14.025 MHz, VFO B 7.025 MHz). |
| Hamlib model ID | Numer modelu Hamlib (`rigctl -l`), 1–100000. `1` = Dummy, `2` = NET rigctl. |
| Transport | `Serial port` lub `TCP / rigctld`. TCP wymaga modelu `2`, model `2` wymaga TCP. |
| Serial device / Baud rate | Port, np. `/dev/ttyUSB0` lub `COM3`, i prędkość 1200–115200 (domyślnie 9600); prędkość jest sprawdzana z zakresem obsługiwanym przez model. |
| RTS / DTR | Sterowanie liniami szeregowymi Hamlib: `Unchanged` (domyślnie), `On` lub `Off`. |
| Host / TCP port | Adres `rigctld` (domyślnie `127.0.0.1:4532`). |
| Connect automatically at startup | Automatyczne połączenie przy starcie. |
| Polling interval | Odstęp odczytu statusu CAT (250 ms–5 s; domyślnie 1 s). |
| Connection timeout | Timeout Hamlib w ms (100–30000; domyślnie 3000). |

Przyciski: **Test** (jednorazowa próba: częstotliwość, emisja, liczba VFO,
dual RX), **Save & connect**, **Disconnect**, **Save only**, **Cancel**.

Komunikacja z radiem działa w osobnym wątku. Brak danych z CAT przez ponad 5 s
oznaczany jest w nagłówku panelu jako **CAT STALE**.

### SO2V (dual VFO)

Dostępne, gdy podłączone radio udostępnia dwa VFO. Zaznacz **SO2V (dual VFO)**
— pojawi się drugi panel QSO (VFO B) z własnym znakiem, pasmem, emisją,
wymianą i wskaźnikiem dubli. **RX focus A/B** wybiera aktywny odbiornik.
Radio bez jednoczesnego odbioru na dwóch VFO jest oznaczane **SO2V, no dual
RX** i wyświetlane jest ostrzeżenie. SO2V i SO2R wykluczają się.

### SO2R (dwa radia)

Skonfiguruj i połącz Radio A i Radio B, potem zaznacz **SO2R (two radios)**.
Każdy panel QSO jest kierowany do swojego radia; **Active radio** wybiera radio
dla bandmapy. Awaria jednego radia nie zatrzymuje drugiego. Nadawanie CW
automatycznie korzysta z radia aktywnego panelu QSO i jego aktywnego VFO.
Przed zmianą radia nadawczego zatrzymaj trwające CW; gdy kolejka jest pusta,
keyer przełącza połączenie automatycznie według konfiguracji docelowego radia.

### Sterownik SO2R OTRSP

Wybierz **Radio → OTRSP SO2R controller…** i skonfiguruj opcjonalny kontroler
OTRSP. Obsługiwane są połączenia szeregowe (9600, 8N1) oraz TCP. Po włączeniu
program wysyła wybór radia TX i odbioru zgodnie z aktywnym panelem QSO, a także
zmiany pasma i emisji. **Verify transmit radio before CW transmission** przed
przekazaniem CW do keyera odpytuje kontroler komendą `?TX`; brak potwierdzenia
właściwego radia blokuje nadawanie.

Tryb odbioru może podążać za radiem TX, wybierać tylko Radio A/B albo kierować
oba odbiorniki do stereo. Opcjonalne mapowanie pasm na wyjścia `AUX` ma format
`20m=1, 40m=2`; port AUX wybiera się osobno dla każdego radia. Używaj AUX tylko
zgodnie z konfiguracją podłączonego urządzenia.

OTRSP nie steruje rotatorem ani samodzielnie nie zapewnia przełączania PTT lub
audio. Sprawdź konfigurację i działanie kontrolera przed pracą na antenie;
zgodność zależy od urządzenia.

## 8. DX cluster i bandmapa

**Radio → DX cluster…**

![DX cluster](./images/dx-cluster.png)

| Pole | Opis |
|---|---|
| Host | Adres serwera Telnet clustera (wymagany). |
| Telnet port | Domyślnie `7300`. |
| Station callsign | Znak do logowania (domyślnie znak stacji). |

Klient obsługuje negocjację Telnet, prompt logowania, parsowanie linii
`DX de …`, zapis spotów w SQLite (stare spoty są usuwane) oraz automatyczne
ponowne łączenie (odstęp rosnący do 30 s). Aby pracować z kilkoma clusterami,
wybierz **Radio → DX cluster…** dla każdego serwera; aktywne połączenie dla
wysyłania wybiera się nad listą ogłoszeń. **Radio → Disconnect DX cluster**
rozłącza wszystkie połączenia. Lista skonfigurowanych hostów jest zapisywana
i ponownie łączona przy następnym uruchomieniu. Kolumna **Source** w panelu
ogłoszeń wskazuje host i port pochodzenia spotu; lokalny skimmer udostępniający zgodny strumień
Telnet można dodać tak samo jak cluster. Bandmapa scala powtórzenia według
znaku, pasma i emisji, zachowując najnowszy spot; panel ogłoszeń
zachowuje każde zgłoszenie z każdego połączenia.

Kolumna **Azimuth** pokazuje kierunek od lokatora własnej stacji do położenia
prefiksu z `wl_cty.dat`. Bez poprawnego lokatora lub danych CTY pozostaje pusta;
jest to kierunek przybliżony, niekoniecznie dokładne położenie stacji.

Pole nad ogłoszeniami wysyła pojedyncze komendy do wybranego połączenia, np.
`SH/DX` albo spot `DX W1AW 14025.0 CQ TEST`. Komenda nie może zawierać znaków
końca linii. Spoty można również wysyłać przez API usługi, podając znak,
częstotliwość i komentarz.

Bandmapa: `Ctrl+Up`/`Ctrl+Down` (lub `Up`/`Down` w tabeli) wybiera spot,
`Enter` lub dwuklik wpisuje znak do aktywnego panelu i stroi aktywne
radio. **New mult only** ogranicza listę do spotów, których rozpoznany mnożnik
nie został jeszcze zaliczony. Okno **Check callsign** pokazuje również `+M`
w komórkach pasmo × emisja, gdzie dany znak przyniesie nowy mnożnik; `M`
oznacza mnożnik już zaliczony. Wynik zależy od danych wymiany i CTY dostępnych
dla danego typu mnożnika. **Operating → Next bandmap spot with a new multiplier** (`Ctrl+Alt+Down`)
przechodzi do następnego spotu, który nie jest duplikatem i którego rozpoznany
mnożnik nie został jeszcze zaliczony; wybór uwzględnia aktywne filtry oraz
przypisanie bandmapy do VFO/radia. Filtry pasma, emisji i kontynentu są niezależne. Rozpoznanie kontynentu
korzysta z załadowanego `wl_cty.dat`; bez pasującego wpisu spot trafia do filtra
**Unknown**. Spoty starsze niż 1 h nie są wyświetlane.

Okno **Needed QSO / Mult** zlicza osobne, aktualne spoty według pasma i emisji:
kolumna **New QSOs** pokazuje stacje, których nie zalicza klucz duplikatu
aktywnego contestu, a **New mults** — rozpoznane, jeszcze niezaliczone klucze
mnożników. Powtórzenia tej samej stacji/pasma/emisji liczone są raz. Kliknięcie
wiersza ustawia pasmo i emisję bandmapy, a jeśli dostępny jest mnożnik,
aktywuje **New mult only**.

Zapisane ustawienie `dxCluster/spotBlacklist` zawiera znaki oddzielone
przecinkami, średnikami lub spacjami. Dokładne dopasowanie ukrywa spot, gdy
pasuje znak stacji albo znak spottera; obecnie brak edytora tego ustawienia w GUI.

## 9. Keyer CW i komunikaty F1–F8

**Radio → CW keyer…**

![Konfiguracja keyera CW](./images/cw-keyer.png)

| Pole | Opis |
|---|---|
| Provider | `Mock (testing)`, `cwdaemon`, `Hamlib`. |
| Host | Host cwdaemon lub rigctld (domyślnie `127.0.0.1`). |
| UDP / rigctld port | cwdaemon: UDP `6789`; rigctld: TCP `4532`. |
| Hamlib model ID, Hamlib transport, Serial device, Baud rate | Parametry osobnego połączenia Hamlib dla CW. |
| Hamlib serial RTS / DTR | Stan linii RTS i DTR (`Unchanged`, `On`, `Off`); dostępne dla transportu szeregowego i stosowane przez Hamlib. |
| Speed (WPM) | Prędkość (domyślnie 25). |

Hamlib otwiera własne połączenie z radiem — jeśli port szeregowy jest już
zajęty przez CAT, użyj `rigctld`. Dla cwdaemon i mocka kolejny komunikat jest
wysyłany dopiero po potwierdzeniu końca nadawania; brak potwierdzenia w czasie
`oczekiwany × 3 + 3 s` zatrzymuje kolejkę z ostrzeżeniem. Dla backendów
Hamlib używających ogólnego `wait_morse` kolejka nieblokująco odczytuje PTT
z wyłączonym cache; pozwala to obsłużyć abort i rozłączenie między odczytami.
Niestandardowe callbacki Hamlib używają szacowanego czasu, dopóki ich semantyka
nie zostanie zweryfikowana.

### Nadawanie tekstu na bieżąco

`Ctrl+K` otwiera małe okno **Live CW input**, zastępujące dock
**CW messages / keyer**. Wpisywany lub wklejany tekst jest od razu kolejkowany
do nadawania, ze spacjami, bez naciskania Enter i bez rozwijania makr.
Nie wybiera się osobnego radia: używane jest aktywne radio i jego VFO
z fokusem RX; w SO2R radio wynika z aktywnego panelu QSO. Wymagana jest emisja
CW i połączony keyer. Ograniczenie cwdaemon do VFO A nadal obowiązuje.

`PageUp` zwiększa, a `PageDown` zmniejsza prędkość o 1 WPM (zakres 5–80).
W emisji CW aktualna prędkość jest widoczna przy zegarze na górnym pasku.
Skróty działają również w oknie nadawania.

Tekstu już przekazanego do keyera nie można edytować. Enter czyści widoczne
pole na kolejną linię, nie przerywając nadawania. `Esc` zatrzymuje nadawanie,
czyści kolejkę i pole; gdy nic nie jest nadawane ani zakolejkowane, `Esc`
chowa okno. Rozpoczęcie ręcznego wpisywania wyłącza Auto CQ.

### Komunikaty F1–F8

| Klawisz | Etykieta | Domyślny tekst |
|---|---|---|
| F1 | CQ | `CQ TEST {MYCALL} {MYCALL} TEST` |
| F2 | Exch | `{SENT}` |
| F3 | TU | `TU {MYCALL}` |
| F4 | My call | `{MYCALL}` |
| F5 | His call | `{CALL}` |
| F6 | QSO B4 | `QSO B4 TU` |
| F7 | ? | `?` |
| F8 | AGN | `AGN` |

Edycja pojedynczego klawisza: **Operating → Edit function key message → Fn**
lub prawy klik na przycisku Fn. Aby skonfigurować wszystkie klawisze w jednym
miejscu, wybierz **Options → CW/RTTY function key messages...**. Można zmienić
etykietę i ręcznie wpisać wspólną treść CW i RTTY dla każdego Fn; obsługiwane są też makra
poniżej. Przywrócenie domyślnych tekstów jest dostępne w oknie konfiguracji.
Wiadomości są zapisywane w ustawieniach aplikacji.

Makra:

| Makro | Wartość |
|---|---|
| `{CALL}` | Znak z aktywnego panelu QSO. |
| `{MYCALL}` | Znak stacji (logu). |
| `{OPERATOR}` | Nazwa operatora z ustawień stacji. |
| `{WPM}` | Aktualna prędkość keyera. |
| `{SERIAL}`, `{NR}` | Następny numer serial contestu, z uwzględnieniem szerokości pola. |
| `{SENT}` | Pełna wymiana nadawana (np. `599 013`). |
| `{NAZWA_POLA}` | Wartość pola wymiany nadawanej, np. `{SERIAL}`, `{REPORT}`, `{ZONE}`. |

Pola warunkowe są wybierane zgodnie z definicją zawodów. Gdy wybór wymaga
danych CTY stacji, ich brak blokuje wysłanie komunikatu używającego tych pól.

Powyższe komunikaty F1–F8 są wysyłane w emisji CW lub RTTY, z kontekstu aktywnego panelu.
`Esc` przerywa nadawanie natychmiast i czyści kolejkę.

### Eksperymentalny natywny odbiór RTTY

Wybierz **Radio → Enable native RTTY RX** (po polsku **Włącz natywny odbiór
RTTY**) i ustaw emisję RTTY w panelu A. Przy pierwszym uruchomieniu pojawią się
panele oscyloskopu XY i tekstu RX; później odtwarzana jest ich zapisana
widoczność. Można je ponownie otworzyć z menu **Window**. Po opuszczeniu RTTY odbiór
zatrzymuje się, a tekst pozostaje zachowany do czasu wyczyszczenia lub
zamknięcia programu. Położenie i widoczność paneli są zachowywane również
po zmianie emisji i ponownym uruchomieniu programu; **Window → Restore
default layout** przywraca domyślną widoczność. Błędy wejścia są pokazywane
w panelu tekstu.
Po przejściowej awarii jawnie wybranego wejścia program ponawia próbę co
około dwie sekundy, pokazuje błąd i ostrzega o możliwym braku tekstu po
wznowieniu. Nie ponawia automatycznie wejścia domyślnego, błędnej konfiguracji,
błędu zamykania ani zmienionej listy urządzeń. W takich przypadkach sprawdź
ustawienia i w razie potrzeby ponownie wybierz wejście; można też wyłączyć i
włączyć natywny odbiór albo opuścić i ponownie wybrać RTTY.

W **Radio → Native RTTY RX settings...** ustaw wejście, kanał (numerowany od 1)
i częstotliwość próbkowania oraz parametry dekodera:
baud, mark, shift, reverse, AFC, ATC, squelch i powrót do liter po spacji.
Podstawowy GTTY Matched (Selective) działa zawsze. Dodatkowo można włączyć
Matched Normal, Correlator, ML oraz codec2; każdy ma osobny panel tekstowy
i można go ponownie otworzyć z menu **Window**. Korzystają z jednego wejścia
audio i częstotliwości próbkowania, a oscyloskop XY pochodzi z podstawowego
dekodera. Przy każdym dodatkowym silniku przycisk **Konfiguruj...** pozwala
wybrać wspólne parametry lub zapisać osobne baud, mark, shift, AFC, ATC,
squelch, reverse i USOS. Profil jest zachowywany również po wyłączeniu silnika.
Silniki różnią się obsługą parametrów: ML nie korzysta z ATC, a codec2
stosuje własne śledzenie częstotliwości niezależnie od przełącznika AFC i
nie korzysta z ATC. codec2 wymaga bibliotek codec2 i libsamplerate
obecnych podczas budowania; w przeciwnym razie jest niedostępny.
Wartość domyślna kanału miesza pierwsze dwa kanały lub używa mono. Zapis
ustawień podczas odbioru zatrzymuje i ponownie uruchamia RX.

Odbiór wymaga PortAudio. Urządzenie inne niż domyślne jest sprawdzane według
indeksu, nazwy i host API; po zmianie listy może wymagać ponownego wyboru.
Urządzeń o identycznej nazwie i host API nie można jednoznacznie rozróżnić;
wybór takiego wejścia zostanie odrzucony. Nazwa, host API i indeks nie są
trwałą tożsamością fizycznego urządzenia: po ponownym podłączeniu należy
sprawdzić właściwe źródło dźwięku. Natywne TX/PTT nie jest
udostępnione. Włączenie tego
odbioru **nie wyłącza** wcześniej skonfigurowanego nadawania przez GTTY.
Fizyczne wejście audio nie zostało jeszcze zweryfikowane; dodatkowe silniki
przetestowano jedynie na sygnałach syntetycznych.

**Radio → Native RTTY AFSK TX settings...** zapisuje wyłącznie eksperymentalną
konfigurację przyszłego nadajnika: wyjście i kanał audio, częstotliwość
próbkowania, parametry AFSK/Baudot, tryb radia oraz czasy PTT. Zapis
**nie uruchamia ani nie udostępnia nadawania** i nie zmienia ustawień GTTY.
Wybór urządzenia wymaga poprawnej enumeracji PortAudio; niejednoznaczne lub
niedostępne wyjścia są odrzucane. Indeks, nazwa i host API nie są trwałą
tożsamością fizycznego urządzenia.

**Radio → Native RTTY FSK TX settings...** zapisuje wyłącznie konfigurację
przyszłego nadajnika: ścieżkę portu, DTR/RTS lub UART/TXD, polaryzację
mark dla DTR/RTS, parametry Baudot, tryb radia i czasy PTT. Limit spóźnienia
linii dotyczy tylko DTR/RTS; UART używa własnego zegara i zaokrągla baud do
liczby całkowitej. Zapis nie otwiera portu, nie sprawdza urządzenia ani
okablowania i nie zmienia działania GTTY. Natywne TX pozostaje niedostępne.
Otwarcie portu może zmienić DTR i RTS: przed przyszłym użyciem trzeba
fizycznie sprawdzić, że żadna z tych linii nie steruje PTT. UART wymaga
zweryfikowanej obsługi pięciu bitów; obecny eksperymentalny backend odrzuca
`ftdi_sio`. Ustawienia nie zastępują sprzętowego interlocku ani testów.

W ustawieniach CAT każdego radia znajduje się domyślnie wyłączona opcja
**Enable experimental CAT PTT**. Zapisanie opcji nie uruchamia nadawania;
zmiana dotyczy następnego połączenia CAT. Pozwala jedynie przyszłemu
nadajnikowi wysyłać żądania PTT przez CAT i nie jest sprzętową blokadą
bezpieczeństwa. Natywne TX nadal nie jest dostępne, a opcja nie zmienia PTT
ani nadawania przez GTTY.

### GTTY — RTTY

Contest Logger integruje się ze zmodyfikowaną wersją
[darvark/GTTY](https://github.com/darvark/GTTY) przez interfejs XML-RPC;
GTTY osobno obsługuje odbiór, audio/FSK i PTT.

1. Zbuduj i uruchom zmodyfikowaną wersję GTTY z metodami
   `gtty.get_contest_clicks` i `gtty.transmit_text`. Wcześniejsza wersja
   z samą obsługą kliknięć nie wystarcza do nadawania.
   Skonfiguruj audio, radio i PTT, ustaw emisję RTTY oraz włącz
   **Preferences → Integration → Enable XML-RPC server**. Domyślny adres to
   `127.0.0.1:7362`. Ustaw w GTTY taki sam znak stacji jak w loggerze.
2. W loggerze wybierz **Radio → GTTY RTTY interface…**, włącz interfejs i podaj
   host oraz port. Status połączenia i stan RX/TX są widoczne na pasku stanu.
   XML-RPC nie ma uwierzytelniania: używaj lokalnego komputera albo zaufanej,
   odizolowanej sieci. Nie wystawiaj portu do Internetu.
3. Otwórz log RTTY w panelu A. Dwuklik znaku w oknie odbioru GTTY wpisuje go
   w Call, zastępując poprzednią wartość. Dwuklik słowa wymiany po `599` lub
   `5NN` wpisuje je kolejno do pierwszego pustego pola wymiany w kolejności
   definicji zawodów, z pominięciem RST. Gdy wszystkie pola są zajęte,
   zastępowane jest ostatnie. Kliknij ponownie, aby ponownie wpisać tę samą
   wartość. Pojedyncze kliknięcie działa tylko w GTTY. Logger odczytuje
   kolejkę zdarzeń co około sekundę, nie stan pól GTTY.
4. W RTTY **F1–F8** rozwijają te same komunikaty co w CW i przesyłają
   gotowy tekst do GTTY. GTTY rozpoczyna nadawanie i wraca do RX po wysłaniu.
   Makra GTTY nie są wywoływane; QSO i numerację prowadzi logger.
   GTTY odrzuca polecenie, gdy nadajnik lub bufor TX jest zajęty.
   Akceptacja polecenia nie potwierdza faktycznego nadania.

#### Połączenie z radiem i kluczowanie

**Oba programy nie muszą być połączone przez CAT.** Logger wysyła do GTTY
gotowy tekst przez XML-RPC; to GTTY generuje sygnał RTTY
i steruje PTT. Logger nie przekazuje GTTY swojego połączenia CAT, częstotliwości
ani poleceń PTT. Osobne połączenie CAT loggera służy m.in. do odczytu
częstotliwości i pasma. Możliwe są trzy warianty:

| CAT loggera | CAT GTTY | Konfiguracja |
|---|---|---|
| Tak | Nie | Logger zajmuje port CAT. GTTY nadaje AFSK lub FSK; PTT zapewnia osobny interfejs DTR/RTS albo poprawnie skonfigurowany VOX. Tryb radia ustaw ręcznie. |
| Nie | Tak | GTTY zajmuje port CAT i może sterować PTT przez CAT. W loggerze ręcznie pilnuj pasma i emisji; nie otrzymuje on częstotliwości z GTTY. |
| Tak | Tak | Oba programy łączą się z jednym `rigctld`, który jako jedyny otwiera fizyczny port CAT. |

Bez CAT w żadnym programie też można pracować przez osobny PTT lub VOX,
ale pasmo i tryb trzeba kontrolować ręcznie. GTTY bez CAT nie przestawia
automatycznie trybu radia; jego **Dial frequency without rig** ustaw zgodnie
z radiem. Logger bez CAT nie zapisuje rzeczywistej częstotliwości z GTTY:
przy eksporcie Cabrillo QSO bez częstotliwości otrzymuje dolną granicę pasma.

Przykład współdzielenia CAT i PTT przez CAT na Linuksie:

```text
Contest Logger -- XML-RPC :7362 --> GTTY -- audio/FSK --> TRX
       |                              |
       +------ CAT przez rigctld -----+------ port CAT --> TRX
                                      +------ PTT przez rigctld --> TRX
```

1. Zamknij bezpośrednie połączenia CAT obu programów. Uruchom `rigctld`
   z modelem Hamlib, portem i prędkością właściwymi dla radia. Przykład
   dla IC-7300, PTT komendą CAT i portu `/dev/ttyUSB0`:

   ```sh
   rigctld -m 3073 -r /dev/ttyUSB0 -s 19200 -P RIG -T 127.0.0.1 -t 4532
   ```

   Model, urządzenie, prędkość i metoda PTT muszą odpowiadać rzeczywistemu
   radiu i ustawieniom Hamlib; nie każde radio obsługuje PTT przez CAT.
   `rigctld` musi działać podczas pracy. Nie wystawiaj jego portu do Internetu.
2. W loggerze w **Radio → Radio A CAT settings…** ustaw backend `Hamlib`,
   model `2`, transport `TCP / rigctld`, host `127.0.0.1`, port `4532`
   i wybierz **Save & connect**. Potwierdź odczyt częstotliwości.
3. W GTTY w **Preferences → Rig** włącz **Enable rig control**, wybierz
   `Hamlib NET rigctl (2)`, **Device** `127.0.0.1:4532`, **PTT method**
   `CAT command` i pozostaw **PTT serial device** puste. W
   **Preferences → Transmit** włącz **Key PTT through the rig**.
   Przy NET rigctl rzeczywistą metodę PTT ustala konfiguracja `rigctld`,
   nie samo ustawienie w kliencie GTTY.
4. Podłącz audio odbiorcze TRX do wejścia wybranego w **Preferences → Audio**
   GTTY. Dla AFSK podłącz też wyjście audio do wejścia DATA/USB radia, wybierz
   **AFSK (audio)** oraz właściwy dla radia tryb DATA lub SSB, a nie jego
   sprzętowy tryb FSK/RTTY. Zacznij od niskiego **AFSK level**.
   Dla prawdziwego FSK wybierz odpowiednią metodę **FSK via serial UART TXD**,
   **DTR** lub **RTS**, ustaw **FSK serial device**, podłącz właściwy interfejs
   do wejścia FSK i ustaw radio w tryb FSK/RTTY. FSK i PTT są odrębnymi
   sygnałami; dobierz okablowanie, polaryzację i porty do radia.
   Port UART FSK nie może jednocześnie być portem CAT.
5. W GTTY ustaw modem `RTTY`. W loggerze wybierz `RTTY` w polu **Mode**
   panelu A, nawet jeśli radio dla AFSK pracuje w DATA/SSB. Zmiana trybu radia
   odczytana przez CAT może ponownie zmienić pole **Mode** loggera.
   Aby uniknąć zbędnego przełączania, można ustawić w GTTY **Rig mode on TX**
   na `(leave)` i ręcznie utrzymywać właściwy tryb radia dla RX i TX.
   Sprawdzaj **Mode** przed nadawaniem i zapisem.
6. Skonfiguruj komunikaty F1–F8 w loggerze. Najpierw sprawdź odbiór,
   a potem PTT i nadawany sygnał na sztucznym
   obciążeniu przy małej mocy. Sprawdź również powrót do RX i abort.

Alternatywnie osobny port PTT można podać w GTTY jako **PTT serial device**
i wybrać **Serial DTR** lub **Serial RTS**. GTTY steruje wtedy tą linią
bezpośrednio, również bez CAT i niezależnie od **Key PTT through the rig**;
nie przypisuj tej samej linii jednocześnie do FSK i PTT. Otwarcie portu może
chwilowo aktywować DTR/RTS i PTT. Dla VOX wybierz `None (VOX)`, wyłącz
**Key PTT through the rig** i skonfiguruj VOX w radiu. Więcej szczegółów:
[GTTY: Rig control](https://github.com/darvark/GTTY/blob/a84ea0cbd613adf83b054cd99180c6865fedcd2b/docs/rig-control.md)
i [Transmitting](https://github.com/darvark/GTTY/blob/a84ea0cbd613adf83b054cd99180c6865fedcd2b/docs/transmitting.md).

**Ograniczenia:** klasyfikacja jest heurystyczna: do trzech słów po `599` lub
`5NN` w tym samym wierszu jest traktowanych jako wymiana, również gdy tekst
może przypominać znak. W razie pomyłki popraw wpis ręcznie; raport odbierany
nie jest przekazywany. Stan sprzed połączenia nie jest kopiowany. GTTY zachowuje
256 zdarzeń; restart, przepełnienie lub utrata połączenia powoduje pominięcie
niepewnych zdarzeń i ostrzeżenie. Sprawdź formularz po ostrzeżeniu oraz przed
zapisem QSO. Dwukliki poza lokalnym RTTY w panelu A są ignorowane. Zwykła wersja
GTTY nie obsługuje tego interfejsu; w takim przypadku logger zgłasza brak
interfejsu kliknięć i nie uruchamia makr.

Sterowanie TX jest ograniczone do lokalnej pracy SO1R na radiu A, bez OTRSP,
logu sieciowego i numerów rezerwowanych przez serwer. Nie ma koordynacji pasma
dla RTTY; nie uruchamiaj niezależnie GTTY ani innego nadajnika na tym samym
torze. `Esc` w RTTY lub **Radio → Abort GTTY transmission** wysyła żądanie
przerwania. Błąd lub timeout oznacza nieznany stan TX — zatrzymaj nadajnik
bezpośrednio w GTTY i sprawdź PTT. Zmiana ustawień, zamknięcie loggera ani
utrata sieci nie gwarantuje wyłączenia nadajnika. Najpierw sprawdź konfigurację
bez podłączonego toru RF. Integrację sprawdzono automatycznie z symulatorem
XML-RPC, nie z fizycznym radiem ani działającą instalacją GTTY.

### Run/S&P, ESM i Auto CQ

- Tryb **Run** lub **Search & Pounce (S&P)** można zmienić w menu
  **Operating** albo na pasku narzędzi; wybór jest zapamiętywany.
  Przy połączonym CAT odstrojenie VFO o więcej niż 3 kHz od częstotliwości
  z chwili włączenia RUN automatycznie przełącza tryb na S&P i wyłącza Auto CQ.
  Liczy się także przestrajanie małymi krokami; dokładnie 3 kHz nie przełącza
  trybu. Ponowne włączenie RUN lub połączenie CAT ustala nowy punkt odniesienia.
- **Enter Sends Message (ESM)** działa, gdy jest włączone w menu **Operating**,
  a aktywny panel pracuje emisją CW. **Operating → Configure ESM messages...**
  ustawia osobne sekwencje per contest; każda niepusta linia jest osobnym
  komunikatem. Domyślnie używane są treści F5 (His call) i F3 (TU). Enter w
  polu Call wysyła sekwencję Call i przechodzi do pierwszego pola wymiany.
  Enter w polu wymiany zapisuje QSO; sekwencja po zapisie jest wysyłana tylko
  po udanym logowaniu. Przy wyłączonym ESM Enter zapisuje QSO standardowo.
- **Auto CQ (F1 repeat)** jest jawnie uruchamiane z menu **Operating**.
  Działa wyłącznie w trybie Run, emisji CW, przy pustym polu Call i gotowym
  keyerze przypisanym do wybranego radia. Wysyła F1, a następne CQ kolejkuje
  po zakończeniu nadawania i 5 sekundach przerwy. Wyłącza się po przejściu do
  S&P, zmianie emisji z CW, wpisaniu znaku, przerwaniu transmisji lub utracie
  połączenia keyera.

## 10. Dane pomocnicze

Menu **File → Support data**:

| Polecenie | Działanie |
|---|---|
| Call history file… | Import CSV/TXT call history (podpowiedzi wymiany, Check partial). Można wczytać wiele plików. |
| Master callsign list from file… | Lista znaków (`MASTER.SCP`/`MASTER.CPY`, jeden znak na linię). |
| Download/update Master.SCP… | Pobiera aktualny `MASTER.SCP` z `supercheckpartial.com` (z kontrolą ETag — pobiera tylko gdy się zmienił). |
| wl_cty.dat from file… | Import bazy prefiksów CTY. |
| Download/update wl_cty.dat… | Pobiera `https://www.country-files.com/cty/wl_cty.dat`. |

CTY służy do wyświetlania kraju i stref CQ/ITU oraz rozwiązywania mnożników
DXCC/stref/kontynentów.

**Contest → Rescore contest…** przelicza punkty wszystkich QSO w bieżącym
lokalnym logu według aktualnej definicji zawodów, chronologicznie uwzględniając
duplikaty i mnożniki. Dotychczasowe punkty zostają zastąpione po potwierdzeniu.
Jeśli reguły wymagają danych geograficznych, załaduj aktualny `wl_cty.dat`;
brak rozpoznania potrzebnego znaku lub strefy blokuje przeliczenie. Operacja
nie jest dostępna dla logów synchronizowanych ani udostępnianych przez serwer.

## 11. Eksport Cabrillo 3.0 i ADIF

### Import ADIF / Cabrillo

**File → Import ADIF / Cabrillo…** odczytuje pliki `.adi`, `.adif`, `.log`,
`.cbr` i `.cabrillo` (format jest rozpoznawany po treści).

1. Wskaż plik i wybierz **Current log** albo **Create a new log…**.
2. Przy tworzeniu logu wybierz właściwe zawody, znak i nazwę. Jeśli identyfikator
   zawodów z pliku pasuje do zainstalowanej definicji, jest wybierany automatycznie.
3. Sprawdź podsumowanie liczby importowanych i pomijanych QSO, następnie potwierdź.

Wymagana jest definicja zawodów logu docelowego. Czas QSO jest interpretowany
jako UTC. Znak stacji w rekordzie musi odpowiadać znakowi logu; jeśli ADIF
go nie zawiera, używany jest znak docelowego logu. Emisje Cabrillo `PH`, `RY`
i `DG` są mapowane na `SSB`, `RTTY` i `DATA`.

Identyczne rekordy (ten sam czas, znak korespondenta, pasmo i emisja) są
pomijane zarówno w pliku, jak i względem istniejącego logu. Inne duple według
reguł zawodów są zachowywane z zerową punktacją. Punkty są przeliczane według
definicji logu docelowego, a nadane numery seryjne są zachowywane.

ADIF obsługuje pola `RST_SENT`/`RST_RCVD`, `STX`/`SRX`,
`STX_STRING`/`SRX_STRING` oraz standardowe pola wymiany (np. `CQZ`, `STATE`,
`ARRL_SECT`, `GRIDSQUARE`). Tekst wymiany jest mapowany według kolejności pól
w definicji zawodów; działa też zapis `nazwa=wartość` eksportowany przez aplikację.
Cabrillo obsługuje wiersze `QSO:` z wymianą właściwą dla wybranej definicji
i opcjonalnym końcowym numerem nadajnika. Niejednoznaczny układ lub brak
wymaganej wymiany powoduje jawny błąd, bez zgadywania danych.

Błąd rekordu lub zapisu przerywa cały import — nie pozostawia części QSO ani
pustego nowego logu. Anulowanie potwierdzenia również niczego nie zapisuje.
Import do logu synchronizowanego korzysta ze zwykłej kolejki outbox;
stacja z dostępem tylko do odczytu nie może importować.

### Eksport

**File → Export Cabrillo…** i **File → Export ADIF…** walidują log (znaki, czas
UTC, pasmo/częstotliwość, emisję, dublety, pola wymiany) przed zapisem. Przy
błędzie istniejący plik nie jest nadpisywany; zapis odbywa się atomowo przez
plik tymczasowy.

Przy eksporcie Cabrillo można zaznaczyć **Prepare for manual submission to Super Check Partial**
(domyślnie wyłączone). Aplikacja nie wysyła logu automatycznie: SCP nie udostępnia
publicznej specyfikacji API do zgłaszania logów. Po potwierdzeniu zakresu danych
i zapisaniu pliku aplikacja wyświetli instrukcję ręcznego wysłania go jako
załącznika `.log` na `logs@supercheckpartial.com` (bez ZIP-a). Plik Cabrillo
zawiera pełne dane QSO; SCP informuje, że przechowuje tylko znaki korespondentów,
nie szczegóły QSO, a przesłane pliki stają się jego własnością.

### WAE QTC

Profile WAE CW, SSB i RTTY udostępniają **Contest → Manage WAE QTC…**. Najpierw
zaloguj zwykłe QSO z korespondentem. W oknie QTC wybierz kierunek (nadanie lub
odbiór), numer grupy i wpisz od 1 do 10 komunikatów: czas UTC `HHMM`, znak oraz
numer seryjny. Numer grupy jest podpowiadany osobno dla każdego korespondenta
i kierunku; można zapisać maksymalnie 10 grup danego kierunku dla partnera.
Osobne akcje **Receive WAE QTC…** i **Send WAE QTC…** otwierają ten sam formularz
w odpowiednim trybie. Podgląd makra tworzy tekst `QTC <grupa> <HHMM> <znak> <serial>`
i można go skopiować przyciskiem **Copy macro**.
Zapis aktualizuje partnerskie QSO w lokalnej bazie i trafia do kolejki
synchronizacji.

Eksport Cabrillo umieszcza wiersz `QTC:` bezpośrednio po partnerskim `QSO:`;
eksport ADIF przechowuje transfer w polu `APP_CONTESTLOGGER_QTC`. Liczba zapisanych
wiadomości QTC zwiększa punkty logu. Punktacja WAE nie jest jeszcze pełną
implementacją regulaminu: mnożniki jednostek WAE/DXCC zależne od regionu stacji
nie są modelowane, dlatego wynik zgłoszony jako `CLAIMED-SCORE` może być
niekompletny i wymaga niezależnego sprawdzenia.

### Contest Online ScoreBoard

W **Options → Online scoreboard settings…** można włączyć lub wyłączyć publikowanie
z tego stanowiska oraz podać znak konta i hasło serwisu. Domyślnie wysyłanie jest
wyłączone. Hasło jest przechowywane w systemowym magazynie sekretów (na Linuksie
wymaga `secret-tool` i działającego magazynu Secret Service); puste pole hasła
pozostawia zapisane hasło bez zmian.
Wyłączenie publikowania zatrzymuje wysyłanie, ale nie usuwa zapisanego hasła.

Aktualnie obsługiwane są CQ WW CW/SSB i CQ WPX CW/SSB. Wynik z otwartego logu
jest wysyłany przez HTTPS co 5 minut, a po błędzie próba jest ponawiana po minucie.
Stan i błędy są widoczne na pasku stanu. Nieobsługiwane zawody, nierozpoznane
mnożniki lub nieobsługiwane kategorie nie są wysyłane. We wspólnym logu włącz
publikowanie tylko na jednym wyznaczonym stanowisku; klient synchronizuje log
przed wysłaniem i wstrzymuje publikację bez połączenia. Wysłanie wyniku online
nie zastępuje zgłoszenia logu organizatorowi.

### Broadcast N1MM UDP

**Options → N1MM UDP broadcast settings…** konfiguruje adres IP i port odbiorcy
(domyślnie `12060`). Broadcast jest jawnie wyłączony do momentu zaznaczenia
opcji włączenia. Gdy jest aktywny, każde nowo zapisane QSO jest wysyłane jako
XML N1MM `contactinfo`; błąd lokalnego wysłania jest zgłaszany, ale QSO pozostaje
zapisane. **File → Broadcast full log to N1MM UDP…** uruchamia osobno
potwierdzaną wysyłkę całego logu, jednym datagramem na QSO.

UDP nie potwierdza obecności odbiorcy ani dostarczenia wiadomości. Sukces
wysłania z aplikacji nie oznacza odbioru przez zewnętrzne narzędzie; przy
wysyłaniu dużego logu datagramy są nadawane kolejno bez potwierdzeń.

### Skąd pochodzą pola nagłówka Cabrillo

| Pole | Źródło |
|---|---|
| `CREATED-BY` | `Contest Logger <wersja>` |
| `CONTEST` | `cabrillo.contest` z definicji YAML (np. `CQ-WPX-CW`), w przeciwnym razie identyfikator definicji wielkimi literami |
| `CALLSIGN` | znak logu (*New log*) lub znak stacji |
| `LOCATION`, `CLUB`, `OPERATORS`, `SOAPBOX`, `CATEGORY-*` | właściwości logu (*New log* / *Log properties*) |
| `CATEGORY-BAND` (brak) | jedno pasmo w QSO → to pasmo, inaczej `ALL` |
| `CATEGORY-MODE` (brak) | jedna emisja → `CW`/`SSB`/`RTTY`/`DIGI`, inaczej `MIXED` |
| `CATEGORY-POWER` (brak) | klasa mocy z *Operator and station* (`HIGH`/`LOW`/`QRP`) |
| `CATEGORY-ASSISTED`, `CATEGORY-TRANSMITTER`, `OPERATORS` (brak, `SINGLE-OP`) | `NON-ASSISTED`, `ONE`, znak stacji |
| `GRID-LOCATOR`, `NAME`, `EMAIL`, `ADDRESS` (do 6 linii), `ADDRESS-CITY`, `ADDRESS-STATE-PROVINCE`, `ADDRESS-POSTALCODE`, `ADDRESS-COUNTRY` | *Options → Operator and station* |
| `CLAIMED-SCORE` | wynik policzony według punktacji definicji |

QSO są zapisywane chronologicznie; QSO bez częstotliwości z CAT otrzymują dolną
krawędź pasma (np. `1800` dla 160 m). Emisje: USB/LSB/SSB → `PH`, RTTY → `RY`,
FT8/FT4/dane → `DG`.

ADIF zawiera znak, czas, pasmo, emisję, częstotliwość (jeśli zapisana) oraz
wymianę nadaną i odebraną.

### Okno *Operator and station*

![Operator and station](./images/operator-station.png)

| Pole | Klucz ustawień | Pole Cabrillo |
|---|---|---|
| Station callsign | `station/callsign` | `CALLSIGN` (gdy log nie ma własnego znaku) |
| Operator name | `station/operatorName` | `NAME` |
| Grid locator | `station/grid` | `GRID-LOCATOR` |
| Power class | `station/powerClass` | `CATEGORY-POWER` (gdy brak w logu) |
| E-mail | `station/email` | `EMAIL` |
| Address | `station/address` | `ADDRESS` |
| City | `station/city` | `ADDRESS-CITY` |
| State/province | `station/stateProvince` | `ADDRESS-STATE-PROVINCE` |
| Postal code | `station/postalCode` | `ADDRESS-POSTALCODE` |
| Country | `station/country` | `ADDRESS-COUNTRY` |

## 12. Kopie zapasowe i odtwarzanie

- **File → Back up database…** — spójna kopia online z kontrolą integralności.
- **File → Automatic backup settings…** pozwala włączyć/wyłączyć automatyczne
  kopie, ustawić minimalny odstęp (1–365 dni) i liczbę zachowywanych najnowszych
  plików (1–365). Domyślnie kopia powstaje codziennie i zachowywanych jest 30
  plików na log. Kopia jest tworzona przy otwieraniu pliku (także przy starcie
  aplikacji), gdy minął ustawiony odstęp. Każdy plik ma osobny katalog kopii.
- **Contest → Restore previous YAML definition…** przywraca wybraną poprzednią
  wersję definicji w katalogu szablonów; bieżąca wersja jest wcześniej zachowywana.
  Reguły już utworzonego logu pozostają niezmienione.
- **File → Support data → Restore previous downloaded support data…** umożliwia
  rollback pobranego Master.SCP lub wl_cty.dat. Pliki są walidowane przed zmianą.
- Poprzednie wersje definicji są w `contests/versions/`, a pobranych danych
  pomocniczych w `support-data-versions/` w katalogu danych aplikacji.
- Baza pracuje w trybie WAL z `synchronous=FULL`; przy starcie wykonywany jest
  `quick_check`. Uszkodzona baza nie jest po cichu zastępowana.
- Odtwarzanie (przy zamkniętym programie):

  ```sh
  contest_logger --restore-backup ~/.local/share/ContestLogger/backups/<identyfikator-pliku>/automatic-2026-10-16.sqlite
  ```

  Odtwarzany jest ostatnio otwarty plik logu. Poprzednia baza jest zachowywana
  obok odtworzonej. Aby przenieść log, zamknij program przed kopiowaniem pliku
  lub skorzystaj z kopii online, która nie wymaga plików WAL/SHM.

## 13. Menu — pełna lista poleceń

| Menu | Polecenie | Skrót |
|---|---|---|
| **File** | New log… | `Ctrl+N` |
| | Open log… | `Ctrl+O` |
| | Log properties… | |
| | Export Cabrillo… | |
| | Export ADIF… | |
| | Import ADIF / Cabrillo… | |
| | Broadcast full log to N1MM UDP… | |
| | Back up database… | |
| | Support data → Call history file… / Master callsign list from file… / Download/update Master.SCP… / wl_cty.dat from file… / Download/update wl_cty.dat… | |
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
| | Abort CW transmission | `Ctrl+Esc` (także `Esc` podczas nadawania) |
| **Options** | Operator and station… | |
| | N1MM UDP broadcast settings… | |
| | Online scoreboard settings… | |
| | Network operation… (Praca w sieci…) — wybór serwer/klient | |
| | Start/stop network server… | |
| | Disconnect network | |
| | Network status and queue… | |
| | CW/RTTY function key messages… | |
| **Window** | Pokaż/ukryj każde okno narzędziowe; Restore default layout | |

### Praca w sieci — serwer i klienci

Na każdej stacji otwórz log tego samego typu, z identyczną definicją zawodów
YAML. Wybierz **Opcje → Praca w sieci... / Options → Network operation...**,
a następnie rolę **Server / Serwer** albo **Client / Klient** i nazwę stacji.
Nazwa musi być unikalna wśród serwera i wszystkich jego klientów; wielkość liter
i spacje na początku/końcu nie odróżniają nazw.

Serwer pyta o adres nasłuchu, port (domyślnie TCP 7443) i limit klientów
(1–256). Udostępnia aktualnie otwarty log i zapisuje w nim QSO klientów.
Nie ma osobnej bazy ani potrzeby tworzenia lub importowania „centralnego logu”.

Klient podaje IP serwera i port. Używany jest jego obecnie otwarty log;
po sprawdzeniu definicji jego UUID zostaje powiązany z logiem serwera.
Nazwa logu może być inna. Lokalne QSO są zachowane i wysyłane automatycznie.
Logu z historią synchronizacji z innym serwerem nie przepina się automatycznie.
Zmiany, także edycje i usunięcia, są przekazywane na bieżąco.

Panel **Network stations** i okno statusu pokazują serwer oraz klientów.
**Disconnect network** rozłącza klienta lub zatrzymuje serwer bez kasowania
logu i kolejki. Zmiana otwartego logu również zatrzymuje pracę w sieci.
Opcjonalny autostart dotyczy zapisanego, aktualnie otwartego logu.

Połączenie używa zwykłego TCP: bez TLS, certyfikatów, tokenów i logowania.
Używaj wyłącznie zaufanej sieci LAN; nie wystawiaj portu w Internecie
i nie współdziel pliku SQLite między komputerami.

### Status sieci i podłączone stacje

Otwórz **Options → Network status and queue...**. Oprócz lokalnego stanu
połączenia, rewizji, kolejki i rezerwacji numerów okno pokazuje podłączone
stacje wybranego logu: nazwę komputera (**Computer**), znak stacji
(**Station callsign**), operatora (**Operator**), zgłaszane pasmo (**Band**),
emisję (**Mode**) i stan **Connected**.
Własna stacja ma oznaczenie **Connected (this station)**. Nazwa komputera
jest pobierana z systemu, a znak i operator z konfiguracji **Operator and
station...** (znak aktywnego logu ma pierwszeństwo). Zmiana tych ustawień
jest przekazywana bez ponownego łączenia.

**Sync now** uruchamia opróżnianie outboxa i pobranie brakujących rewizji.
Wynik pokazuje liczbę wysłanych operacji, pobranych zdarzeń, czas oraz
informację o błędach/konfliktach. **Check consistency** jest oddzielnym,
tylko do odczytu audytem skrótów QSO dla tej samej rewizji. Wymaga pustej
kolejki; rozbieżność jest zgłaszana, ale nie powoduje automatycznej podmiany
danych ani outboxa.

Opcjonalny dok **Window → Network stations** pokazuje tę samą bieżącą listę
w głównym oknie. Pasmo i emisja pochodzą z aktywnego panelu QSO stacji;
wartości są wysyłane przy zmianie oraz w heartbeat. **Stale** oznacza brak
aktualizacji przez ponad 45 sekund, a **No radio data** — brak odebranego
stanu pracy. Lista zawiera aktywne sesje wybranego logu, nie historię
połączeń.

Są to aktywne, zarejestrowane sesje, a nie historyczna lista stacji.
UUID identyfikuje stację w protokole, ale nie potwierdza jej tożsamości i nie
jest wyświetlany w tabeli. Dla pustego opisu lub starszego klienta/serwera bez
obsługi opisów wyświetlane jest **Not provided**, nie UUID. Nazwa, znak i
operator są deklarowane przez klienta, niezweryfikowane przez serwer i służą
wyłącznie do opisu sesji.

Lista jest odświeżana po otwarciu, co 5 sekund, po zmianie stanu połączenia
oraz przyciskiem **Refresh**. W bieżącym trybie każda połączona stacja ma
odczyt i zapis. GUI Host korzysta z lokalnego
serwera, jeśli Client nie jest połączony z wybranym logiem. Po rozłączeniu
bez aktywnego Hosta tabela jest czyszczona z komunikatem o niedostępności,
a błąd pobrania jest pokazywany nad tabelą. Dla logu bez aktywnych sesji
pokazywana jest liczba 0.

### Koordynacja nadawania CW

W trybie sieciowym przed wysłaniem CW logger żąda od serwera wyłącznej zgody
na wybrane pasmo. Gdy pasmo jest zajęte, komunikat wskazuje blokującą stację.
Zgoda dotyczy wszystkich logów obsługiwanych przez ten serwer i jest odnawiana
w czasie pracy kolejki CW. Nieustawione pasmo, brak połączenia lub starszy serwer
bez obsługi koordynacji blokują nowe nadawanie CW. Praca lokalna bez sieci
pozostaje bez zmian.

Po utracie łączności bieżący komunikat może się dokończyć, ale oczekująca
kolejka jest anulowana. Zmiana pasma lub emisji w panelu powiązanym z kolejką
również anuluje oczekujące komunikaty. Serwer utrzymuje blokadę przez
10 sekund po wykryciu rozłączenia; bez odnawiania wygasa ona po 10 sekundach.
Po każdym uruchomieniu serwer wstrzymuje nowe zgody na 10 sekund. Przed
uruchomieniem pracy sieciowej należy zakończyć lokalną kolejkę CW. Jawne
wybranie **Disconnect network** przełącza stację do pracy lokalnej, w której
zgoda serwera nie jest wymagana; nie używaj tego do obchodzenia blokady.

**To nie jest sprzętowy interlock.** Ręczne PTT, inne programy i starsi klienci
mogą nadawać bez zgody; zaktualizuj wszystkie stacje. Przy keyerze bez
potwierdzenia końca TX logger szacuje zakończenie, więc blokada może zostać
zwolniona zbyt wcześnie. Po awarii nadawanie może trwać dłużej niż 10 sekund
i nałożyć się na inną stację. Operator odpowiada za rzeczywisty stan radia
i zgodność wybranego pasma z częstotliwością nadajnika.

## 14. Skróty klawiszowe

### Globalne (w całym oknie głównym)

| Skrót | Działanie |
|---|---|
| `Ctrl+N` | Nowy log |
| `Ctrl+O` | Otwórz log |
| `Alt+O` | Ustaw znak bieżącego operatora, niezależnie od znaku stacji |
| `Ctrl+Q` | Zakończ program |
| `F1`–`F8` | Wspólny komunikat CW lub RTTY przez GTTY |
| `Ctrl+K` | Otwórz okno nadawania CW na bieżąco |
| `PageUp` / `PageDown` | Zwiększ / zmniejsz prędkość CW o 1 WPM (5–80) |
| `Esc` | Przerwij GTTY w RTTY albo CW; w bezczynnym oknie CW schowaj je |
| `Ctrl+Esc` | Przerwij CW oraz wyślij żądanie przerwania do włączonego GTTY |
| `Ctrl+W` | Wyczyść aktywny panel QSO |
| `Ctrl+Tab` | Przełącz panel QSO A/B (SO2V/SO2R) |
| `Ctrl+Up` / `Ctrl+Down` | Poprzedni / następny spot w bandmapie |

### W panelu QSO

| Klawisz | Działanie |
|---|---|
| `Enter` | Zapisz QSO; z ESM w CW: Call wysyła F5 i przechodzi do wymiany, Enter w wymianie zapisuje QSO i po sukcesie wysyła F3 |
| `Spacja` | Następne pole wymiany odbieranej; po ostatnim — powrót do Call |
| `Tab` / `Shift+Tab` | Standardowe przejście między polami (Qt) |

### W bandmapie i oknie clustera

| Klawisz / mysz | Działanie |
|---|---|
| `Up` / `Down` | Wybór spotu |
| `Enter` | Wpisz znak spotu i nastrój radio |
| Dwuklik | jw. |

### Inne

| Miejsce | Klawisz / mysz | Działanie |
|---|---|---|
| Okno CW, pole tekstu | `Enter` | Wyślij tekst |
| Log | Dwuklik | Edycja QSO |
| Pasek F1–F8 | Prawy klik | Edycja wspólnego komunikatu CW i RTTY |

**Options → Operator callsign…** (`Alt+O`) pozwala szybko ustawić znak operatora,
np. przy pracy pod znakiem klubowym. Znak jest zapamiętywany na tej instancji
programu i wyświetlany obok znaku stacji. Jest używany przez makro `{OPERATOR}`,
N1MM UDP i identyfikację klienta sieciowego. Nie zmienia znaku stacji, danych
kontaktowych Cabrillo ani właściwości `OPERATORS` logu. Puste pole usuwa osobny
znak i przywraca dotychczasowe użycie nazwy operatora z ustawień stacji.
| Check partial | Klik | Wstaw znak do pola Call |

## 15. Opcje konfiguracji (QSettings)

Wszystkie opcje są ustawiane z poziomu okien programu; tabela służy jako
odniesienie (np. do kopiowania konfiguracji między komputerami).

### Stacja — `station/*`

`callsign`, `operatorName`, `grid`, `powerClass`, `email`, `address`, `city`,
`stateProvince`, `postalCode`, `country` — patrz [rozdział 11](#okno-operator-and-station).

### Praca operatorska — `operating/*`

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `operating/runMode` | `0` (Run) | `0` = Run, `1` = Search & Pounce |
| `operating/esmEnabled` | `false` | Włącza ESM dla paneli pracujących emisją CW |

### Radia — `radio/A/*`, `radio/B/*`

| Klucz | Typ | Domyślnie | Znaczenie |
|---|---|---|---|
| `backend` | int | `0` (Hamlib) | `0` = Hamlib, `1` = Mock |
| `transport` | int | `0` (Serial) | `0` = port szeregowy, `1` = TCP/rigctld |
| `modelId` | int | `1` | Model Hamlib |
| `devicePath` | string | — | Port szeregowy |
| `host`, `port` | string, int | `127.0.0.1`, `4532` | rigctld |
| `baudRate` | int | `9600` | Prędkość portu |
| `rtsState`, `dtrState` | int | `0` (`Unchanged`) | Linie szeregowe Hamlib: `0` = bez zmian, `1` = On, `2` = Off |
| `timeoutMs` | int | `3000` | Timeout połączenia Hamlib w milisekundach |
| `pollIntervalMs` | int | `1000` | Interwał odpytywania CAT w milisekundach |
| `autoConnect` | bool | `false` | Łączenie przy starcie |
| `radio/so2vEnabled` | bool | `false` | Stan przełącznika SO2V |

Starsze ustawienia bez grupy `A` (`radio/backend` itd.) są czytane dla Radio A.

### Keyer CW — `cw/*`

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `cw/type` | `2` (Mock) | Provider: `0` = Hamlib, `1` = cwdaemon, `2` = Mock |
| `cw/radioIndex` | `0` | Radio CW (0 = A, 1 = B) |
| `cw/host`, `cw/port` | `127.0.0.1`, `6789` | cwdaemon / rigctld |
| `cw/wpm` | `25` | Prędkość |
| `cw/hamlib/modelId`, `transport`, `devicePath`, `baudRate`, `rtsState`, `dtrState`, `host`, `port` | jak radio | Połączenie Hamlib dla CW |
| `cw/functionKeys/F1..F8/label`, `…/text` | tabela w rozdziale 9 | Komunikaty F1–F8 |

### GTTY — `gtty/*`

`enabled` (domyślnie `false`), `host` (`127.0.0.1`) i `port` (`7362`)
przechowują lokalną konfigurację XML-RPC.

### DX cluster — `dxCluster/*`

`host`, `port` (`7300`), `callsign` (znak stacji), `spotLifetimeMinutes`;
`connections` przechowuje listę hostów i jest ponownie łączona przy starcie.

### Interfejs — `ui/*`

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `ui/language` | `en` | `en` = English, `pl` = Polski. Zmiana w **Options → Language** jest stosowana od razu do napisów objętych katalogiem tłumaczeń. |

### N1MM UDP — `n1mmUdp/*`

| Klucz | Domyślnie | Znaczenie |
|---|---|---|
| `n1mmUdp/enabled` | `false` | Jawne włączenie automatycznego broadcastu nowych QSO |
| `n1mmUdp/address` | `127.0.0.1` | Docelowy adres IP |
| `n1mmUdp/port` | `12060` | Docelowy port UDP |

### Nowy log — `newLog/*`

`lastContest`, `CLUB`, `LOCATION`, `CATEGORY-OPERATOR` (`SINGLE-OP`),
`CATEGORY-ASSISTED` (`NON-ASSISTED`), `CATEGORY-POWER` (`HIGH`),
`CATEGORY-STATION` (`FIXED`), `CATEGORY-TRANSMITTER` (`ONE`),
`CATEGORY-OVERLAY` i pozostałe ostatnio użyte kategorie.

### Wymiana nadawana

`contest/sentExchange/<id-zawodów>/<pole>/vfo0` i `…/vfo1` — ostatnia wartość
pola wymiany nadawanej dla danego kontekstu.

### Dane pomocnicze — `supportData/*`

| Klucz | Znaczenie |
|---|---|
| `callHistory`, `callHistoryFiles` | Ostatni plik / lista plików call history |
| `masterCpy`, `masterCpyFiles` | Lista znaków z pliku |
| `masterScpPath`, `masterScpEtag` | Pobrany `master.scp` i jego ETag |
| `ctyDat` | Ścieżka `wl_cty.dat` |

### Sesja i okno

| Klucz | Znaczenie |
|---|---|
| `session/activeContestId` | Log otwierany przy starcie |
| `ui/mainWindowGeometry`, `ui/mainWindowStateV2` | Geometria i układ docków |

## 16. Przykłady konfiguracji

### 16.1 Własna definicja zawodów (YAML)

```yaml
schema_version: 1
id: sp-sprint-cw
name: SP Sprint CW (przykład)
description: Wymiana RST + numer + województwo.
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

Import: **Contest → Import YAML definition…** lub przycisk **Import YAML…**
w oknie *New log*. Pełny opis kluczy: [Definicje_zawodow.md](./Definicje_zawodow.md).

### 16.2 Radio przez port szeregowy (Hamlib)

Okno *Radio A CAT settings*: Backend `Hamlib`, model np. `3073` (IC-7300),
Transport `Serial port`, Serial device `/dev/ttyUSB0` (Windows: `COM3`),
Baud rate `19200`, zaznaczone *Connect automatically at startup*.
Na Linuksie użytkownik musi należeć do grupy `dialout`.

### 16.3 Radio przez rigctld (współdzielenie z innymi programami)

```sh
rigctld -m 3073 -r /dev/ttyUSB0 -s 19200 -T 127.0.0.1 -t 4532
```

W programie: Backend `Hamlib`, model `2` (NET rigctl), Transport
`TCP / rigctld`, Host `127.0.0.1`, TCP port `4532`. Ten sam `rigctld` może być
użyty przez keyer CW typu Hamlib.

### 16.4 Keyer cwdaemon

```sh
cwdaemon -d ttyUSB1 -p 6789 -s 28
```

W programie (**Radio → CW keyer…**): Provider `cwdaemon`, Host `127.0.0.1`,
UDP port `6789`, Speed `28`.

### 16.5 DX cluster

Host np. `dxc.example.org` (dowolny serwer DX Spider/AR-Cluster), port
`7300`, znak `SN6U`.

### 16.6 Plik call history

```text
CALL,NAME,QTH,ZONE,EXCHANGE
SP5ZZ,ADAM,WARSZAWA,15,
DL1ABC,HANS,BERLIN,14,
K3LR,TIM,PA,5,
```

Bez nagłówka: wiersze rozdzielone spacjami w kolejności `CALL NAME QTH EXCHANGE`.
Rozpoznawane kolumny: `CALL`/`CALLSIGN`, `NAME`, `QTH`, `STATE`, `GRID`,
`SECTION`, `SERIAL`, `REPORT`, `EXCHANGE` oraz nazwy pól wymiany.

### 16.7 Fragment pliku ustawień (`…/config/ContestLogger/ContestLogger.ini`)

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

Edytuj plik tylko przy zamkniętym programie. Wartości `cw/type`: `0` = Hamlib,
`1` = cwdaemon, `2` = Mock; `radio/A/backend`: `0` = Hamlib, `1` = Mock;
`radio/A/transport`: `0` = port szeregowy, `1` = TCP. Zalecane jest ustawianie
przez okna konfiguracji.

### 16.8 Wynikowy nagłówek Cabrillo

Dla logu z okna *New log* (CQ WPX CW, SINGLE-OP, LOW) i ustawień jak wyżej:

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

## 17. Ograniczenia i funkcje niezaimplementowane

### Reguły zawodów

- Wbudowane definicje to **profile startowe**, nie certyfikowane implementacje
  regulaminów. Definicje YAML obsługują warunkowe pola wymiany odbieranej
  (`required_when`), warunkowe pola wymiany nadawanej zależne od lokalizacji
  stacji (`when`) oraz uporządkowane reguły punktacji QSO
  (`qso_point_rules`). Reguły punktacji mogą uwzględniać pasmo, emisję,
  odebraną wymianę i metadane CTY; pierwsza pasująca reguła wygrywa.
- Dostępne typy mnożników to `exchange`, `exchange_prefix`, `prefix`, `dxcc`
  i `country`. Reguły punktacji i mnożników mogą być warunkowe; `wl_cty.dat`
  dostarcza metadane geograficzne, a `multiplier_band_weights` pozwala ustawić
  wagę mnożnika zależnie od pasma.
  Mnożniki DXCC/kraju oraz warunki geograficzne wymagają załadowanego
  `wl_cty.dat`; bez danych CTY wartość mnożnika może pozostać nierozwiązana.
  Prefiks WPX jest wyznaczany regułą programu, którą należy zweryfikować dla
  znaków portable.
- EU DX (`eudx.yaml`) nie ma ustawionego identyfikatora Cabrillo — eksport
  użyje `EUDX`; sprawdź wymagania organizatora.
- Kategorie Cabrillo specyficzne dla zawodów oraz zasady wysyłki logu należy
  sprawdzić przed wysłaniem.

### Log i edycja

- Pole wyszukiwania logu dopasowuje fragment znaku lub wymiany. Filtry pasma,
  emisji i ważności można łączyć z wyszukiwaniem; domyślny widok pozostaje
  chronologiczny. Wyniki są liczone dla całego aktywnego logu, ale tabela
  renderuje maksymalnie 1000 najnowszych dopasowań.
- Podpowiedzi w polu Call dopasowują prefiks znaku z Master.SCP/MASTER.CPY,
  call history i bieżącego logu; wybrana sugestia jest wstawiana jawnie,
  bez automatycznego zastępowania wpisanego tekstu.
- Usunięcie QSO z potwierdzeniem i cofnięcie lokalnej zmiany są dostępne;
  ograniczenia undo opisano w sekcji audytu QSO.
- Brak wydruku i statystyk graficznych. Okno *DX Cluster announcements*
  przechowuje maks. 500 ostatnich ogłoszeń.
- Synchronizacja centralnego logu jest wdrożona, ale niezatwierdzona do
  pracy w zawodach: pozostają pełne testy awaryjne, próba odzyskiwania
  w środowisku docelowym i pilotaż 2–3 stacji. Szczegóły w
  [Siec.md](../Siec.md) i [TODO.md](../TODO.md).
- ESM ma celowo podstawową regułę: CW Call/Enter wysyła F5 i przechodzi do
  wymiany, a Enter po wymianie zapisuje QSO i po sukcesie uruchamia sekwencję
  wiadomości skonfigurowaną per contest. Same sekwencje ESM nie są warunkowane
  polami wymiany.

### Radio, SO2V i SO2R

- CAT przetestowano na Hamlib Dummy i `rigctld`; testy na różnych modelach
  radia i platformach nie zostały jeszcze przeprowadzone.
- Paczka Windows (CI) jest budowana **bez Hamlib** — na Windows dostępny jest
  tylko backend Mock, chyba że zbudujesz program z własnym Hamlib.
- SO2V: trasowanie TX/keyera nie zostało zweryfikowane na sprzęcie (Hamlib CW
  przekazuje jawnie VFO A/B; TX podąża za fokusem RX i nagłówek panelu oznacza
  aktywny tor `◀ TX`. Wiadomości zachowują docelowy VFO także w kolejce.
  cwdaemon nie obsługuje wyboru VFO, więc nadawanie na VFO B jest blokowane.
  Zachowanie wymaga jeszcze potwierdzenia na fizycznym radiu/Hamlib.
- SO2R: opcjonalny sterownik OTRSP obsługuje wybór TX/RX, pasmo, emisję i
  wyjścia AUX; działanie wymaga weryfikacji z konkretnym kontrolerem. Nie ma
  bezpośredniego sterowania PTT, przełączaniem audio ani rotatorem.
- Brak własnego sterowania PTT, DVK (komunikaty głosowe) oraz komunikatów FT8.
  Komunikaty RTTY mogą być nadawane przez zewnętrzne GTTY z ograniczeniami
  opisanymi w [sekcji GTTY](#gtty--rtty).
- Natywny odbiór RTTY i dodatkowe dekodery są eksperymentalne;
  natywne nadawanie RTTY oraz integracja z MMTTY nie są dostępne.

#### RTTY i MMTTY

Integracja z MMTTY nie jest obecnie dostępna. Oficjalne materiały
[MMTTY Engine](https://hamsoft.ca/pages/programmers/mmtty-engine.php) opisują
tryb zdalny sterowany komunikatami okien Windows. Programista może rejestrować
komunikat `MMTTY`, wysyłać polecenia do okna MMTTY, a znaki odbioru i nadawania
otrzymywać jako zdarzenia `TXM_CHAR`. Interfejs umożliwia również sterowanie
TX/RX. To podejście wiąże integrację z Windows i cyklem życia procesu MMTTY;
udokumentowany tryb zdalny wymaga okresowej komunikacji z aplikacją
nadrzędną, w przeciwnym razie MMTTY może zakończyć działanie. Dokumentacja
Engine na stronie jest datowana na 2003 r., dlatego zgodność z bieżącymi
wersjami Windows/Engine wymaga praktycznej weryfikacji.

Materiały programistyczne udostępniają [MMTTY Engine 1.68a](https://hamsoft.ca/pages/programmers/programmer-downloads.php)
z dokumentacją, przykładami i kodem, a osobno także kontrolkę ActiveX oraz
emulację TNC. Przed użyciem lub redystrybucją składników należy zapoznać się
z warunkami użycia SDK. Samo udostępnienie programu/SDK nie potwierdza, że
można dołączyć je do instalatora Contest Loggera.

Rozsądny pierwszy etap to proof of concept na Windows: uruchomić MMTTY,
zestawić kanał zdalny, wyświetlić odbierane znaki, odróżnić RX od TX oraz
pozwolić operatorowi jawnie wstawić tekst do pól QSO. Odbierany ciąg nie
powinien automatycznie tworzyć ani zatwierdzać QSO. Dopiero po weryfikacji
kierunku znaków, PTT/TX, zamykania procesu i współdzielenia karty dźwiękowej
oraz portów COM można rozważyć sterowanie nadawaniem tekstu. MMTTY i
Contest Logger mogą konkurować o te same zasoby audio/COM; nie należy
zakładać ich bezpiecznego współdzielenia bez testu z konkretnym radiem i
konfiguracją.

Do czasu takiej integracji użyj MMTTY osobno i przenieś odebrany callsign oraz
wymianę ręcznie do formularza loggera; walidacja, dupe-check i zapis QSO
pozostają w Contest Loggerze.

### Keyer CW

- Hamlib CW używa nieblokującego odczytu PTT dla backendów z ogólnym
  `wait_morse`; callbacki niestandardowe używają szacowanego czasu. To
  zachowanie wymaga jeszcze walidacji na fizycznych radiach.
- Brak obsługi WinKeyer.
- Dostępne makra CW: `{CALL}`, `{MYCALL}`, `{OPERATOR}`, `{WPM}`, `{SERIAL}`,
  `{NR}`, `{SENT}` i pola wymiany nadawanej. Nie ma jeszcze makra zwiększającego
  numer, np. `{NR}+1`.

### DX cluster i bandmapa

- Spoty starsze niż 1 h nie są pokazywane.
- Filtr kontynentu wymaga aktualnego `wl_cty.dat`; nieznane znaki można wyświetlić
  przez filtr **Unknown**.

### Inne

- Język można wybrać jako English lub Polski w **Options → Language**; napisy
  objęte katalogiem zmieniają się od razu, bez restartu. Formularz QSO i połączenia
  pozostają aktywne. Nieprzetłumaczone komunikaty pozostają po angielsku.
- Brak okna ustawień ogólnych — konfiguracja rozproszona jest po oknach
  w menu *Radio* i *Options*.
- Obsługa sprzętu (porty szeregowe, uśpienie/wybudzenie systemu) wymaga walidacji
  na fizycznych konfiguracjach — patrz [TODO.md](../TODO.md).

## 18. Rozwiązywanie problemów

| Objaw | Przyczyna / rozwiązanie |
|---|---|
| `This build does not include Hamlib support.` | Program zbudowany bez Hamlib — użyj Mock albo przebuduj z `-DLOGGER_ENABLE_HAMLIB=ON`. |
| `TCP / rigctld transport requires Hamlib model 2 (NET rigctl).` | Przy transporcie TCP ustaw model `2`. |
| `Baud rate … is outside this radio's supported range` | Wybierz prędkość obsługiwaną przez model. |
| Nagłówek panelu pokazuje **CAT STALE** | Brak odpowiedzi radia > 5 s — sprawdź kabel/port lub `rigctld`. |
| F1–F8 nic nie wysyłają | Sprawdź emisję i keyer CW albo status/ustawienia GTTY dla RTTY; sprawdź komunikat operatora. |
| `SO2V requires one connected radio with two accessible VFOs…` | Radio niepodłączone, ma jeden VFO lub włączone jest SO2R. |
| `DX cluster settings required` | Podaj host i znak. |
| Eksport odrzucony | Komunikat wskazuje QSO i pole; popraw je dwuklikiem w logu. |
| Uszkodzona baza przy starcie | Odtwórz kopię: `contest_logger --restore-backup <plik>`. |

## 19. Regenerowanie zrzutów ekranu

Zrzuty w `docs/images/` generuje narzędzie `tools/doc_screenshots.cpp` na
danych demonstracyjnych (tymczasowa baza i ustawienia, radio Mock):

```sh
cmake -S . -B build -DCONTEST_LOGGER_BUILD_DOC_TOOLS=ON
cmake --build build --target doc_screenshots
QT_QPA_PLATFORM=offscreen ./build/doc_screenshots docs/images
```
