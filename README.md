# Contest Logger

Wieloplatformowy logger zawodów krótkofalarskich dla systemów Linux i Windows,
napisany w C++20 i Qt 6. Obsługuje lokalne logi SQLite, definicje zawodów YAML,
walidację wymiany, sprawdzanie duplikatów, punktację i mnożniki, wprowadzanie
QSO z klawiatury, łączność CAT z radiem, opcjonalne sterowanie SO2R przez OTRSP
oraz opcjonalną synchronizację aktualnie otwartego logu serwera przez zwykły TCP
w sieci LAN.
Integracja RTTY bazuje na [GTTY ](https://github.com/gjyoung1974/GTTY);
szczegóły konfiguracji i wymagane interfejsy opisuje
[instrukcja użytkownika](docs/Instrukcja_obslugi.md#gtty--rtty).
Dostępny jest także eksperymentalny natywny odbiór RTTY z wyborem wejścia
audio: **Radio → Enable native RTTY RX** oraz **Native RTTY RX settings...**.
Natywne nadawanie nie jest jeszcze dostępne; włączenie odbioru nie wyłącza
skonfigurowanego nadawania przez GTTY.
Podczas zwykłego dopisywania chronologicznych QSO wynik i tabela logu są
aktualizowane przyrostowo; edycje i operacje wymagające ponownego przeliczenia
odświeżają stan logu.

English: [README](README.en.md) · [implemented features](FEATURES.md).

![Contest logger](contest_logger.png)

**[Instrukcja użytkownika](docs/Instrukcja_obslugi.md)** zawiera zrzuty ekranu, opis
konfiguracji, skróty klawiszowe i znane ograniczenia. **[Architektura
aplikacji](docs/Architektura.md)** opisuje moduły i ich zależności. Przegląd
zaimplementowanych funkcji znajduje się w [FUNKCJONALNOSCI.md](FUNKCJONALNOSCI.md).

## Wymagania

- CMake 3.21 lub nowszy, kompilator C++20 i narzędzie budowania.
- Qt 6.2 lub nowszy: Core, Widgets, Sql, Network, SerialPort, LinguistTools
  oraz Test (Test jest potrzebny tylko do budowania testów).
- Wtyczka sterownika SQLite dla Qt (`QSQLITE`); używana przez nią SQLite musi
  obsługiwać UPSERT (SQLite 3.24.0 lub nowsza).
- yaml-cpp 0.7 lub nowszy; CMake nie sprawdza numeru wersji.
- Hamlib do sprzętowej obsługi CAT i CW jest opcjonalna; zalecana wersja to
  4.6.3 lub nowsza. Bez niej backend Hamlib jest niedostępny.
- PortAudio jest opcjonalne i wymagane do natywnego odbioru RTTY. Można je
  wyłączyć przez `-DLOGGER_ENABLE_RTTY_AUDIO=OFF`.
- Opcjonalny dekoder RTTY codec2 wymaga bibliotek codec2 i libsamplerate;
  można go wyłączyć przez `-DLOGGER_ENABLE_RTTY_CODEC2=OFF`.

Szczegóły, w tym ograniczenia starszych wersji Hamlib i weryfikację zależności,
opisuje [instrukcja budowania](docs/Budowanie.md#wymagania-i-wersje).

## Budowanie i testy

Wersja Release bez testów:

```sh
cmake --preset release
cmake --build --preset release
```

Wersja Debug z testami:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --test-dir build/debug -C Debug --output-on-failure
```

GitHub Actions buduje i uruchamia testy, w tym UI, w systemach Ubuntu 24.04,
Debian 13 i Fedora 45. Job Ubuntu z AddressSanitizer i UndefinedBehaviorSanitizer
używa Hamlib 4.7.2; pozostałe joby używają bibliotek systemowych. CI sprawdza
też kod C++ za pomocą Cppcheck i składnię skryptów powłoki. Wykrywanie wycieków
jest wyłączone w jobie sanitizerów, ponieważ Qt offscreen może pozostawiać
alokacje przy zamykaniu.

Przy pierwszym uruchomieniu aplikacja tworzy katalog danych wyznaczony przez
Qt. Znajdują się w nim konfiguracja
`config/ContestLogger/ContestLogger.ini` (obsługiwana przez `QSettings`) oraz
katalog `contests/` z kopiami wbudowanych definicji YAML. Domyślny katalog w
systemie Linux to `~/.local/share/ContestLogger/`, a w Windows:
`%APPDATA%\ContestLogger\`. Istniejące ustawienia są jednorazowo
kopiowane do pliku INI, bez usuwania oryginału. Brakujące wbudowane definicje
są odtwarzane przy uruchomieniu; istniejące pliki nie są nadpisywane.

Każdy log jest osobnym plikiem SQLite w lokalizacji wybranej przez użytkownika.
**File → New log…** po wyborze zawodów otwiera okno zapisu pliku, a
**File → Open log…** (`Ctrl+O`) wybiera plik z dysku. Nazwa logu odpowiada nazwie
pliku bez rozszerzenia `.lcl`; data nie jest dopisywana automatycznie. Istniejące
logi `.sqlite` nadal można otwierać.
Plik zawiera QSO, definicje YAML, dane stacji, wymianę, makra CW/ESM oraz kopie
używanych list SCP, call history i CTY. Nie wymaga oryginalnych plików pomocniczych.
Porty CAT, konfiguracja urządzeń, sieci i wygląd okien pozostają lokalne.
Przed przeniesieniem pliku zamknij log/program albo wykonaj kopię przez
**Back up database…** (SQLite WAL). Dawna wspólna baza `contest-logger.sqlite`
pozostaje nietknięta; nie jest automatycznie konwertowana. Logi ze starszej
wersji można wyeksportować do ADIF/Cabrillo i zaimportować do nowych plików.

Jeśli Hamlib znajduje się w niestandardowym katalogu, podczas konfiguracji
CMake podaj `HAMLIB_INCLUDE_DIR` i `HAMLIB_LIBRARY`. Szczegółowe instrukcje
budowania i pakowania dla Linuxa i Windows znajdują się w
[docs/Budowanie.md](docs/Budowanie.md).

## Definicje zawodów YAML

Definicje używają schematu w wersji 1. Nieznane klucze, błędny YAML,
niepoprawne wyrażenia regularne, powtórzone pola oraz nieobsługiwane typy
wymiany lub mnożników są odrzucane z komunikatem wskazującym źródło błędu.

```yaml
schema_version: 1
id: serial-sprint
name: Serial Sprint
description: Zawody CW z automatycznie nadawanym numerem seryjnym.

bands: [80m, 40m, 20m]
modes: [CW]

exchange:
  sent:
    - name: report
      label: Raport sygnału
      type: rst
      default: "599"
    - name: serial
      label: Numer seryjny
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

Typy pól wymiany to `rst`, `serial`, `integer`, `text`, `grid`, `callsign`
i `enum`. Pola mogą określać m.in. `required`, `generated`, `default`,
`pattern`, `width`, `min` i `max`. Mnożniki mogą być oparte na polu wymiany,
prefiksie WPX lub danych CTY: `exchange`, `exchange_prefix`, `prefix`,
`dxcc` i `country`. Mnożniki DXCC/kraju wymagają wczytanego pliku
`wl_cty.dat`; strefy i kontynent z CTY mogą być używane w warunkach reguł.
Punktacja może używać reguł warunkowych i wag mnożników per pasmo
(`multiplier_band_weights`). Numeracja seryjna rozpoczyna się od większej
z wartości:
`serial_start` lub najwyższego numeru zachowanego w logu.

Dołączone definicje są profilami startowymi, a nie certyfikowanymi
implementacjami wszystkich regulaminów. Przed użyciem należy sprawdzić
punktację, warunki i aktualne zasady organizatora. Pełny opis składni znajduje
się w [docs/Definicje_zawodow.md](docs/Definicje_zawodow.md).

## Dane pomocnicze

Menu **File > Support data** służy do wczytywania historii znaków w CSV/TXT,
`master.cpy` i standardowego `wl_cty.dat`. Pliki są walidowane, ich ścieżki
zapisywane w konfiguracji, a dane ponownie wczytywane przy starcie. Historia
znaków uzupełnia podpowiedzi wymiany, a dane CTY dostarczają kraju, DXCC,
kontynentu i stref CQ/ITU.

## Funkcje i ograniczenia

- Logowanie i edycja QSO, walidacja wymiany, duplikaty, numery seryjne,
  punktacja i mnożniki.
- Przyrostowe dopisywanie najnowszego QSO do stanu punktacji i widocznej tabeli;
  pełne odświeżenie pozostaje dostępne dla zmian wymagających ponownego
  przeliczenia.
- CAT przez Hamlib lub backend Mock, tryby SO2V/SO2R w zakresie opisanym
  w instrukcji, opcjonalny kontroler OTRSP (serial/TCP) do routingu TX/RX,
  pasma, emisji i AUX, keyer CW Hamlib/cwdaemon/Mock oraz klient DX Cluster.
- Niezależny wygląd 16 paneli: kolory, fonty 8–32 pkt, podgląd, zapis
  i reset w **Opcje → Wygląd okien...**, osobno dla A/B. Preferencje
  pozostają lokalne. [Instrukcja](docs/Instrukcja_obslugi.md#indywidualny-wygląd-paneli--stan-wdrożenia)
  opisuje obsługę, a [plan odbioru](docs/Plan_implementacji.md)
  wskazuje pozostałą ręczną weryfikację Windows/Linux.
- Eksport Cabrillo 3.0 i ADIF, kopie zapasowe SQLite oraz import logów.
- **Opcje → Praca w sieci...**: wybór roli serwer/klient i unikalnej nazwy
  stacji. Serwer zapisuje łączności klientów bezpośrednio w otwartym logu,
  bez tworzenia osobnego logu centralnego. Klienci muszą otworzyć log z tą
  samą definicją zawodów; jego nazwa i lokalny UUID mogą być inne.
  Łączności i zmiany są synchronizowane automatycznie, a panel stacji pokazuje
  serwer i klientów. Połączenia używają TCP bez TLS i logowania.
  Każda stacja ma własną bazę SQLite; nie współdziel pliku bazy przez sieć.
- W pracy sieciowej nadawanie CW z loggera wymaga zgody serwera na pasmo;
  odmowa wskazuje blokującą stację. Po utracie połączenia bieżący komunikat
  może się dokończyć, ale kolejka jest anulowana. Jest to koordynacja
  programowa, nie sprzętowy interlock: ręczne PTT, inne programy i starsi
  klienci mogą ją ominąć. Szczegóły i ograniczenia:
  [koordynacja nadawania CW](docs/Instrukcja_obslugi.md#koordynacja-nadawania-cw).

Trusted TCP nie szyfruje ruchu i nie uwierzytelnia klientów. Każda stacja,
która może połączyć się z serwerem, otrzymuje dostęp do odczytu i zapisu;
zaufanie do LAN/VPN oraz ograniczenia firewall stanowią jedyną granicę dostępu.
Nie wystawiaj portu serwera do Internetu. Synchronizacja sieciowa nie jest
zatwierdzona do pracy w zawodach. Przed wdrożeniem potrzebne są pełne testy
awarii, próba odtworzenia kopii w środowisku docelowym i pilotaż wielostacyjny.
Szczegóły opisują
[Siec.md](Siec.md) i
[docs/Praca_sieciowa.md](docs/Praca_sieciowa.md).

## Dokumentacja

- [Instrukcja użytkownika](docs/Instrukcja_obslugi.md) — konfiguracja, praca z logiem,
  radiem, CW, DX Clusterem, eksportem i kopiami zapasowymi.
- [Architektura aplikacji](docs/Architektura.md) — diagramy architektury
  i zależności modułów.
- [Budowanie i wydawanie](docs/Budowanie.md) — kompilacja, pakiety,
  Hamlib, eksport, odzyskiwanie danych i testy sprzętowe.
- [Definicje zawodów](docs/Definicje_zawodow.md) — składnia YAML.
- [Audyt regulaminów contestów](docs/Walidacja_definicji_zawodow.md) — zakres profili,
  potwierdzone reguły i pozostałe ograniczenia.
- [Stan synchronizacji](Siec.md) — aktualny tryb sieciowy, ograniczenia
  bezpieczeństwa i status implementacji.
- [Operacje serwera synchronizacji](docs/Praca_sieciowa.md) — trusted
  TCP, ograniczenia sieci/firewall, backup i odzyskiwanie serwera.
- [Funkcje programu](FUNKCJONALNOSCI.md) — zestawienie zaimplementowanych
  możliwości.
