# Architektura aplikacji

Contest Logger jest aplikacją C++20 zbudowaną w CMake i opartą na Qt 6.
Wspólna biblioteka `logger_core` udostępnia logikę domenową, trwały zapis,
integracje radiowe i usługi sieciowe. Korzystają z niej dwa niezależne
programy: interfejs graficzny `contest_logger` oraz bezinterfejsowy serwer
`contest_logger_server`.

## Architektura uruchomieniowa

```mermaid
flowchart LR
    OP["Operator"]
    GUI["contest_logger<br/>src/main.cpp"]
    UI["logger_ui<br/>okno główne i dialogi"]
    CORE["logger_core<br/>logika i usługi wspólne"]
    LOCAL[("SQLite lokalne<br/>logi, konfiguracja, spoty")]

    RADIO["Radio CAT<br/>Hamlib / Mock"]
    CW["Keyer CW<br/>Hamlib / cwdaemon / Mock"]
    OTRSP["Kontroler SO2R<br/>OTRSP / serial / TCP"]
    CLUSTER["DX Cluster<br/>TCP / Telnet"]

    SYNC_CLIENT["Klient synchronizacji"]
    TRANSPORT["Trusted TCP<br/>bez TLS i logowania"]
    SERVER["contest_logger_server<br/>src/server_main.cpp"]
    SYNC_SERVER["Serwer synchronizacji"]
    CENTRAL_REPO["CentralRepository"]
    CENTRAL_DB[("SQLite centralne")]

    DEFINITIONS["Definicje contestów<br/>YAML"]
    SUPPORT["Dane pomocnicze<br/>wl_cty.dat, call history, master.cpy"]
    EXTERNAL["Zewnętrzne biblioteki<br/>Qt 6, yaml-cpp, SQLite"]

    OP --> GUI --> UI --> CORE
    CORE --> LOCAL
    CORE --> RADIO
    CORE --> CW
    CORE --> CLUSTER
    UI --> OTRSP
    CORE --> SYNC_CLIENT --> TRANSPORT --> SYNC_SERVER
    SERVER --> CORE
    SYNC_SERVER --> CENTRAL_REPO --> CENTRAL_DB
    CORE --> DEFINITIONS
    CORE --> SUPPORT
    CORE --> EXTERNAL
```

Interfejs graficzny i serwer używają oddzielnych baz SQLite. Klient nie otwiera
pliku bazy centralnej: komunikuje się przez trusted TCP bez szyfrowania i
uwierzytelniania klientów. W bieżących ścieżkach GUI Client/Host i serwera CLI
każda połączona stacja otrzymuje dostęp do odczytu i zapisu; sieć LAN/VPN oraz
firewall są jedyną granicą dostępu. Połączenie musi pozostać w zaufanej,
zamkniętej sieci i nie może być wystawione do Internetu. Serwer CLI oraz Host
uruchamiany z GUI są oddzielnymi trybami pracy; nie należy uruchamiać ich
równocześnie na tym samym katalogu danych. W trybie lokalnym synchronizacja
sieciowa nie jest wymagana.

## Sterowanie SO2R przez OTRSP

Opcjonalny `OtrspController` działa w dedykowanym wątku i łączy GUI z
kontrolerem przez port szeregowy albo TCP. `MainWindow` przekazuje wybór TX/RX
na podstawie aktywnego panelu QSO oraz zmiany pasma i emisji; mapowanie AUX
może ustawiać zewnętrzne wyjście dla każdego radia i pasma. Przy włączonej
weryfikacji przed nadaniem CW wymagane jest potwierdzenie `?TX`; timeout,
rozłączenie lub niezgodny fokus blokują przekazanie CW do keyera. OTRSP nie
obsługuje w tej aplikacji sterowania rotatorem, PTT ani audio.

## Koordynacja nadawania CW

W trybie sieciowym `MainWindow` przed przekazaniem CW do keyera uzyskuje
dzierżawę zgłoszonego pasma od `SyncServer`: przez `SyncClient` albo
bezpośrednio, gdy GUI jest hostem. Serwer przydziela pasmo jednej sesji
w swoim procesie, niezależnie od logu, i zwraca nazwę stacji przy odmowie.
Dzierżawa jest odnawiana w czasie pracy kolejki; jej wygasanie i 10-sekundowy
okres ochronny po starcie ograniczają skutki awarii.

`CwKeyerWorker` przed wysłaniem kolejnego komunikatu sprawdza lokalny termin
zgody i generację kolejki. Po utracie zgody oczekujące komunikaty są
anulowane, natomiast aktualnie wysyłany może się dokończyć. W trybie lokalnym
zgoda sieciowa nie jest wymagana. Koordynacja nie obejmuje ręcznego PTT,
starszych klientów ani zewnętrznego oprogramowania; szacowany koniec TX
i skończony czas wygasania nie gwarantują bezpieczeństwa toru RF. Ograniczenia
opisuje [instrukcja użytkownika](USER_GUIDE.md#koordynacja-nadawania-cw).

## Metadane wyglądu paneli

`MainWindow::appearancePanels()` udostępnia rejestr 16 elementów interfejsu
(`AppearancePanel` w `include/logger/ui/appearance_panel.h`). Każdy wpis
wiąże stałe ID z widgetem przez `QPointer`, nazwą tłumaczoną przy odczycie
oraz domyślnymi kolorami i fontami. Formularze A/B mają osobne ID mimo
wspólnego `objectName`. ID bandmap identyfikują panele, nie aktualnie
sterowane radio: `bandmapA` to dodatkowy panel Radio A, `bandmapB` to panel
główny, używany również w SO1R.

Rejestr powstaje raz po utworzeniu widgetów, przed odświeżaniem danych.
Wartości zależne od stylu systemowego są odczytywane po polerowaniu stylu;
kolory semantyczne z QSS, pędzli elementów i własnego rysowania są opisane
oddzielnymi rolami. Rejestr jest wyłącznie inwentaryzacją: nie nakłada
stylów, nie zapisuje preferencji i nie dodaje menu konfiguracji.
Kontrakt mechanizmu i stan odbioru opisuje
[plan wyglądu okien](APPEARANCE_IMPLEMENTATION_PLAN.md).

### Model nadpisań i lokalny zapis

Moduł `appearance_settings.h/.cpp` w `logger_ui` definiuje
`AppearanceOverrides`: mapę ID panelu na kolory i rozmiary czcionek.
Model zawiera tylko jawne nadpisania, nie kopię ustawień domyślnych.
Usunięcie roli, panelu lub wyczyszczenie mapy oznacza odpowiedni reset.

`resolvePanelAppearance()` łączy metadane panelu z nadpisaniami bez
modyfikacji widgetów. Zmienia w fontach tylko rozmiar, zachowując rodzinę,
pogrubienie, kursywę i przekreślenie. Dozwolony rozmiar to 8–32 pt.
Nieznane role i nieprawidłowe wartości są zgłaszane przez wynik błędu.

`loadAppearanceSettings()` i `saveAppearanceSettings()` przyjmują
`QSettings` w grupie głównej. Korzystają wyłącznie z przestrzeni
`ui/appearance/<panelId>/`. Kolory zapisuje się jako `#AARRGGBB`;
rozmiar roli `text` pod `fontPointSize`, a pozostałych pod
`<role>PointSize`, np. `receivedExchangePointSize`. Odczyt dopuszcza
poprawny `QColor` i nazwy/napisy kolorów oraz całkowite rozmiary
zapisane liczbowo lub tekstowo, ale nie wartości bool ani zmiennoprzecinkowe.

Odczyt odrzuca błędne/nieznane wpisy z listą diagnostyczną i zachowuje
pozostałe nadpisania. Nie naprawia pliku automatycznie. Błąd dostępu lub
formatu pliku zwraca `false` i komunikat, bez podmiany wyjściowego modelu.
Zapis waliduje całą mapę przed zmianami, zastępuje tylko przestrzeń
wyglądu, wywołuje `sync()` i sprawdza `status()`. Błąd zapisu jest jawny;
`QSettings` nie stanowi transakcji bazy danych. Inne ustawienia nie są
usuwane. Moduł nie dotyka SQLite, synchronizacji ani `ui/colorPalette`.

### Stosowanie wyglądu w GUI

Po rejestracji paneli, przed wczytaniem danych, `loadWindowAppearance()`
wczytuje lokalne nadpisania. Diagnostyka trafia do logu i na pasek stanu
(15 sekund), bez modalnego okna i bez automatycznego usuwania złych wpisów.
Brak nadpisań zachowuje dotychczasowy wygląd.

`MainWindow::applyAppearanceOverrides()` najpierw waliduje cały model,
następnie podmienia rozwiązane wartości i aktualizuje tylko zmienione
panele. Nie zapisuje ustawień, nie przeładowuje QSO i nie przelicza wyniku.
Pusta mapa resetuje wygląd, nie układ docków. Edytor opisany poniżej
wykorzystuje to API do podglądu i odtwarzania zatwierdzonego stanu.

`appearance_style.h/.cpp` tworzy QSS ograniczony właściwością
`appearancePanelId`, także dla viewportów, nagłówków i narożników tabel.
Fonty są nakładane tylko na widgety oznaczone rolą, nie bezwarunkowo na
wszystkich potomków. Nowe pola wymiany otrzymują aktualne role podczas
`rebuildQsoForm()`. Wiersze uwzględniają największą rolę fontu elementów,
a nagłówki mają niezależną metrykę. Pola i selektory wykorzystują metryki
tekstu oraz stylu, zamiast polegać wyłącznie na stałych szerokościach.

Bazowy rozmiar fontu propaguje się do ról o zgodnym domyślnym rozmiarze,
roli nieważnego QSO oraz osi/wykresu. Bazowe kolory obejmują zwykłe
szczegóły, tło i opisy własnego rysowania; nagłówek dziedziczy tło tylko,
jeżeli jego kolor domyślny był taki sam. Jawna wartość roli ma pierwszeństwo,
a znaczeniowe kolory, np. duplikatu, nie są zastępowane zwykłym tekstem.

Elementy list i tabel przechowują klucze ról w danych `Qt::UserRole + 100`
do `+102`. Wspólne funkcje stylują nowe elementy i aktualizują istniejące
w miejscu, zachowując zaznaczenie i tożsamość elementów. Greyline,
oś bandmapy i wykres Rate używają map rozwiązanych kolorów w `paintEvent`,
aby nie utożsamiać wszystkich warstw z pojedynczą rolą `QPalette`.

### Geometria, skalowanie i odświeżanie

Kontenery przewijania powstają przy rejestracji paneli, przed wczytaniem
preferencji. Zachowują dotychczasowe korzenie, ID, fonty dziedziczone
i domyślne wskazówki rozmiaru. Przy własnych fontach pozwalają zmniejszyć
panel i przewijać zawartość, także formularze A/B, pływające docki i CW.
Tabele korzystają z własnego przewijania; Summary przy większych fontach
nie blokuje poziomego paska. Reset przywraca poprzednią politykę.

Podgląd porównuje modele, QSS, fonty i role elementów. Sam kolor nie
przelicza geometrii. Zmiana fontu skaluje kolumny oraz wylicza minima
z nagłówków, bez pełnego dopasowywania do wszystkich wierszy.
Dynamiczne nagłówki jawnie powiększają istniejące sekcje mniejsze od minimum,
także po przejściu na IARU przy 32 pt. Odczyt danych i naliczanie punktacji
nie są częścią tej ścieżki. Dopiero po zastosowaniu
całej paczki i ułożeniu rodziców odtwarzane jest przewinięcie: także koniec
logu i kotwica zawijanej listy, gdy inny panel zmienił dostępną przestrzeń.
Nie przebudowuje się pól ani elementów modeli; fokus, kursor i zaznaczenie
pozostają zachowane.

Oś bandmapy używa `contentsRect()` wyznaczonego z metryk fontu oraz
wspólnych prostokątów etykiet do rysowania i hit-testingu. Podziałki
nie zagęszczają się ponad dostępną wysokość, a etykiety o jednakowej
częstotliwości zajmują osobne kolumny. Przy braku miejsca pomija się
etykiety, nie znaczniki. Rate ma osobny, zawijany obszar podpisu i minimum
32 logicznych pikseli na słupki. Nie mnoży się ręcznie wymiarów przez DPR.

Testy offscreen obejmują fonty 8/32 pt, skalowanie 100/150/200% i około
2000 QSO, tryby SO1R/SO2V/SO2R, przełączanie plików z otwartym edytorem
oraz CQ WW/IARU z dynamicznymi kolumnami. Reset układu korzysta ze stanu
domyślnego dokowania zapamiętanego przez `saveState(2)` przy budowie okna,
przed odtworzeniem układu użytkownika. `restoreState()` unika ponownego
usuwania i dzielenia wszystkich doków; nie zmienia nadpisań wyglądu.
Błąd odtworzenia jest raportowany na pasku stanu, bez zapisu błędnego układu.
Ręczny odbiór natywny Windows/Linux oraz przenoszenie między
monitorami o różnym DPI pozostają osobnym etapem weryfikacji.

### Role znaczeniowe i kontrast

`AppearancePanel::colorRoles()` (`appearance_panel.cpp`) zwraca jedynie
role obecne w `defaultColors`, z nazwami tłumaczonymi przy odczycie.
`background`/`foreground` są podstawowe, pozostałe mają `advanced=true`
do wykorzystania w sekcji Zaawansowane edytora. Metadane nie rozszerzają zbioru
akceptowanych kluczy. Historyczne ID w Check callsign są zachowane:
`workedForeground`/`workedBackground` opisują nowy mnożnik, natomiast
`multiplierForeground` opisuje już zaliczony znak; etykiety uwzględniają
tę różnicę.

QSS zaznaczenia obejmuje `::item:selected`, również bez fokusu.
Nadpisuje w renderowaniu kolory elementów, ale nie ich dane ról, kursywę
ani przekreślenie. Formularz ma dodatkową rolę `workedBandForeground`;
surowa lista zaliczonych pasm pozostaje we właściwości etykiety, więc
można odtworzyć jej rich text po zmianie koloru bez ponownego przeglądania QSO.

`appearanceContrastRatio()` przyjmuje poprawne kolory tekstu/tła i
nieprzezroczystą powierzchnię pod panelem. Składa alfa w sRGB, a następnie
oblicza luminancję względną i iloraz WCAG. `appearanceContrastWarnings()`
zwraca tłumaczone ostrzeżenia dla zmienionych par zwykłego tekstu,
pól/fokusu, wymiany nadawanej, zaznaczenia i opisów osi/wykresu poniżej
4,5:1. Przy tłach elementów wewnętrznych uwzględnia powierzchnię panelu.
Nie zgłasza niezmienionych wartości domyślnych ani nie koryguje kolorów
automatycznie; nie jest pełnym audytem wszystkich ról znaczeniowych.

`MainWindow::appearanceWarnings()` wylicza bieżącą listę dla GUI.
`applyAppearanceOverrides()` raportuje zmianę niepustej listy przez
`qWarning` i pasek stanu. Ostrzeżenie nie jest błędem walidacji:
zastosowanie i zapis pozostają dozwolone. Oczekujący komunikat sprawdza
aktualność listy, aby nie pojawił się po resecie. Reset usuwa z paska
tylko własny komunikat, nie inne komunikaty operatorskie.

### Edytor i cykl zatwierdzania

`AppearanceDialog` to jeden niemodalny dialog na `MainWindow`, śledzony
przez `QPointer`. `configureAppearance()` otwiera go z Opcji lub menu
kontekstowego i wybiera panel po stabilnym ID; ponowne wywołanie aktywuje
istniejącą instancję. Edytor nie jest sam panelem podlegającym stylowaniu.

`MainWindow::appearanceOverrides()` udostępnia aktualny model tylko do
odczytu. Dialog przechowuje kopie zatwierdzoną i roboczą. Kontrolki
zmieniają model roboczy i wywołują `applyAppearanceOverrides()` bez zapisu.
Zastosuj/OK używają `saveAppearanceSettings()` i aktualizują punkt powrotu
wyłącznie po sukcesie. Nowy obiekt QSettings przy każdej próbie pozwala
ponawiać zapis po błędzie dostępu. Ostrzeżenie kontrastu nie jest błędem.

`reject()` odtwarza zatwierdzony model dla Anuluj/Escape/krzyżyka.
`MainWindow::closeEvent()` odrzuca otwarty podgląd przed zapisem układu
i zamknięciem. Reset roli/panelu/wszystkich usuwa odpowiednie nadpisania
wyłącznie z modelu roboczego. Błąd zapisu nie zamyka dialogu; diagnostyka
jest jawna w dialogu i logu. QSettings nadal nie gwarantuje transakcji
w razie awarii zapisu, zgodnie z kontraktem modułu ustawień.

Kontrolki powstają z metadanych panelu. Surowe błędne kolory są zachowane
osobno, blokując zapis i zmianę panelu, lecz nie anulowanie. Zmiana
bazowych wartości synchronizuje wyświetlane wartości ról dziedziczonych.
`QColorDialog::currentColorChanged` daje rzeczywisty podgląd koloru z alfa;
anulowanie palety przywraca jej poprzedni model roboczy.

Menu tekstowe są budowane przez `createStandardContextMenu()` i rozszerzane
o wygląd, a nie zastępowane pustym menu. Własne menu QSO jest rozszerzone
oddzielnie. Powiązania nowych pól wymiany powstają w `rebuildQsoForm()`.
Zmiana języka odtwarza etykiety, zachowując ID, dane robocze i Zaawansowane.

### Integracja budowania, tłumaczeń i pomocy

Modele `appearance_panel`, `appearance_settings`, generator
`appearance_style` i `AppearanceDialog` należą do statycznej biblioteki
`logger_ui`, współdzielonej przez aplikację i testy UI. Nie wymagają nowych
zależności poza dotychczasowym Qt. Źródła i nagłówki interfejsu tłumaczeń
są wymienione w `qt_add_translations()`; aplikacja i testy korzystają
z tego samego katalogu `:/i18n/contest_logger_pl.qm`.

Nazwy paneli i ról używają trwałych kontekstów `logger::AppearancePanel`
i `logger::AppearanceColorRole`; dialog i diagnostyka mają własne konteksty.
Audyt `lupdate` potwierdził 127 tekstów modułu z ukończonym polskim
tłumaczeniem i zachowanymi znacznikami podstawień. Nie oznacza to pełnego
pokrycia pozostałych, historycznych tekstów całej aplikacji.

Zasób `resources/contests.qrc` osadza dokumenty pod `:/docs/`, w tym plan
wyglądu, oraz listę funkcji i TODO pod ich ścieżkami głównymi. Pomoc wybiera
`USER_GUIDE.md` według nazwy pliku, nie pozycji na posortowanej liście.
`QTextBrowser::setSource()` z `MarkdownResource` zachowuje adres dokumentu
i poprawne rozwiązywanie odnośników względnych także po zmianie dokumentu.
Brak podręcznika ma jawny komunikat. CMake instaluje kopie dokumentów
w `share/doc/contest-logger/`; preferencje stanowiska nie są częścią zasobów
ani instalacji.

## Zależności modułów

Poniższy diagram przedstawia główne zależności widoczne w modułach C++
i celach zdefiniowanych w CMake. Nie każdy moduł korzysta bezpośrednio
z każdego elementu biblioteki Qt.

```mermaid
flowchart TB
    subgraph APPS["Programy"]
        APP["contest_logger"]
        SERVER_APP["contest_logger_server"]
    end

    subgraph PRESENTATION["Warstwa prezentacji"]
        UI["logger_ui<br/>main_window"]
        DIALOGS["Dialogi<br/>new_log, operator"]
    end

    subgraph CORE["logger_core"]
        subgraph DOMAIN["Domena contestu"]
            TYPES["domain/types"]
            DEF_MODEL["domain/contest_definition"]
            DEF_LOADER["contest/contest_definition_loader"]
            ENGINE["contest/contest_engine"]
        end

        subgraph DATA["Dane i pliki"]
            SQLITE["data/sqlite_repository"]
            APP_DATA["data/application_data"]
            CENTRAL["data/central_repository"]
            IMPORT["data/log_importer"]
            EXPORT["data/log_exporter"]
            SUPPORT_DATA["data/support_data_parser"]
        end

        subgraph SERVICES["Usługi integracyjne"]
            RADIO["radio/radio_service"]
            BAND["radio/band_plan"]
            CW["cw/cw_keyer_service"]
            CLUSTER["cluster/dx_cluster_service"]
            CLIENT["network/sync_client"]
            SERVER["network/sync_server"]
            SECRET["network/secret_store"]
        end
    end

    subgraph DEPS["Biblioteki i magazyny"]
        QT["Qt 6<br/>Core, Widgets, Sql, Network, SerialPort"]
        YAML["yaml-cpp"]
        HAMLIB["Hamlib (opcjonalna)"]
        LOCAL_DB[("SQLite lokalne")]
        CENTRAL_DB[("SQLite centralne")]
        YAML_FILES["Definicje contestów<br/>pliki YAML"]
        SUPPORT_FILES["Dane pomocnicze<br/>CTY, historia znaków"]
    end

    APP --> UI
    APP --> SQLITE
    UI --> DIALOGS
    UI --> ENGINE
    UI --> APP_DATA
    UI --> IMPORT
    UI --> RADIO
    UI --> CLUSTER
    UI --> CW
    UI --> CLIENT
    UI --> SECRET
    DIALOGS --> DEF_LOADER
    DIALOGS --> ENGINE
    DIALOGS --> APP_DATA

    DEF_LOADER --> DEF_MODEL
    DEF_LOADER --> TYPES
    ENGINE --> DEF_MODEL
    ENGINE --> TYPES
    ENGINE --> EXPORT

    SQLITE --> DEF_LOADER
    SQLITE --> EXPORT
    APP_DATA --> DEF_LOADER
    CENTRAL --> DEF_LOADER
    CENTRAL --> ENGINE
    IMPORT --> EXPORT
    IMPORT --> BAND
    EXPORT --> ENGINE
    SERVER_APP --> SERVER
    SERVER_APP --> CENTRAL
    SERVER --> CENTRAL
    SERVER --> DEF_LOADER
    CLIENT --> QT
    SECRET --> QT
    RADIO --> QT
    RADIO -. "gdy dostępna" .-> HAMLIB
    CW --> QT
    CW -. "gdy dostępna" .-> HAMLIB
    CLUSTER --> QT
    SQLITE --> LOCAL_DB
    CENTRAL --> CENTRAL_DB
    DEF_LOADER --> YAML
    APP_DATA --> YAML_FILES
    DEF_LOADER --> YAML_FILES
    SUPPORT_DATA --> SUPPORT_FILES
    UI --> QT
    DIALOGS --> QT
```

Podział bibliotek z CMake:

- `logger_core` zawiera domenę, zapis danych, loader definicji i usługi
  integracyjne. Łączy Qt Core, Sql, Widgets, Network i SerialPort oraz
  `yaml-cpp`. Obsługa Hamlib jest dodawana tylko wtedy, gdy biblioteka
  została włączona i wykryta.
- `logger_ui` zawiera główne okno i zasoby Qt; linkuje `logger_core`.
- `contest_logger` łączy punkt wejścia aplikacji z `logger_ui`.
- `contest_logger_server` łączy punkt wejścia serwera z `logger_core`, bez
  zależności od głównego okna.

## Odpowiedzialności modułów

| Moduł | Rola |
|---|---|
| `domain` | Wspólne typy i model definicji contestu. |
| `contest_definition_loader` | Wczytywanie i walidacja definicji YAML. |
| `contest_engine` | Walidacja QSO, duplikaty, numery seryjne, punkty i mnożniki. |
| `sqlite_repository` | Lokalny zapis logów, migracje schematu i kopie danych. |
| `central_repository` | Kanoniczne dane serwera, zdarzenia synchronizacji i rewizje. |
| `application_data` | Katalogi danych aplikacji, ustawienia i wbudowane definicje. |
| `log_importer` / `log_exporter` | Import oraz walidowany eksport ADIF i Cabrillo. |
| `support_data_parser` | Import historii znaków, `master.cpy` i `wl_cty.dat`. |
| `radio_service` / `band_plan` | Sterowanie CAT, status radia i mapowanie pasm. |
| `cw_keyer_service` | Nadawanie, kolejka komunikatów i providerzy keyera CW. |
| `dx_cluster_service` | Połączenie TCP/Telnet, odbieranie i przechowywanie spotów. |
| `sync_client` / `sync_server` | Klient i serwer synchronizacji trusted TCP używany przez GUI i CLI. |
| `secret_store` | Magazyn sekretów zachowany dla ścieżek TLS/token w kodzie; nie jest używany w bieżącej konfiguracji GUI/CLI. |
| `ui` | Okno główne, formularze operatorskie i interakcja z usługami. |

## Przepływ danych

### Lokalna praca z logiem

1. `application_data` przygotowuje katalog danych, ustawienia i definicje YAML.
2. `contest_definition_loader` wczytuje i sprawdza definicję wybraną dla logu.
3. Interfejs przekazuje QSO do `contest_engine`, który waliduje wymianę,
   rozpoznaje duplikaty i wylicza punkty oraz mnożniki.
4. `sqlite_repository` zapisuje QSO i stan logu. Przy edycji lub imporcie
   dane są ponownie walidowane i przeliczane.
5. `log_exporter` sprawdza końcowe rekordy i zapisuje Cabrillo lub ADIF.

Po otwarciu logu GUI buduje stan punktacji i indeks znaków z chronologicznej
historii. Nowe QSO dopisane na końcu rozszerza ten stan przyrostowo, dzięki
czemu bieżące logowanie nie wymaga ponownego przeglądania całej historii.
Operacje zmieniające istniejące QSO lub kolejność nadal odtwarzają stan
z logu, aby zachować poprawność punktacji, duplikatów i mnożników.

### Synchronizacja centralna

Klient zachowuje lokalną bazę i trwałą kolejkę operacji do wysłania. Po
rejestracji stacji bez poświadczeń przez trusted TCP przesyła zmiany do
serwera, który zapisuje je transakcyjnie przez `central_repository`. Serwer
jest źródłem kanonicznego
stanu centralnego; klienci pobierają kolejne rewizje i aktualizują lokalny
stan. Operacje są ponawiane idempotentnie, a konflikty przekazywane do
jawnego rozstrzygnięcia przez operatora. Numer seryjny wymagający nowej
rezerwacji musi być przydzielony przez serwer; potwierdzona rezerwacja może
zostać użyta offline.

## Powiązane dokumenty

- [Instrukcja użytkownika](USER_GUIDE.md)
- [Format definicji contestów](CONTEST_DEFINITIONS.md)
- [Stan i ograniczenia synchronizacji](../NETWORKING.md)
- [Budowanie i wydawanie](BUILD_AND_RELEASE.md)
