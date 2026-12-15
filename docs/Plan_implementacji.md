# Plan implementacji wyglądu okien

## Cel i status

Plan uzgodniony 2026-12-03: niezależna konfiguracja tła, tekstu i rozmiaru
czcionek paneli, z obsługą podobną do DXLog.

- [x] I. Rejestr paneli i inwentaryzacja obecnych wartości domyślnych.
- [x] II. Model nadpisań, walidacja i lokalny zapis.
- [x] III. Wspólne stosowanie kolorów i czcionek.
- [x] IV. Kolory znaczeniowe i czytelność.
- [x] V. Edytor, podgląd, menu i anulowanie.
- [x] VI. Geometria, DPI i wydajność.
- [ ] VII. Testy automatyczne i odbiór ręczny.
  - [x] Testy automatyczne, regresje i macierz offscreen 100/150/200%.
  - [ ] Ręczny odbiór natywny Windows/Linux i zmiany monitora/DPI.
- [x] VIII. Integracja, tłumaczenia i dokumentacja.

Testy powstają przy każdym etapie; etap VII oznacza również odbiór całości.
Zrealizowane są etapy I–VI, VIII oraz automatyczna część etapu VII.
Edytor w Opcje > Wygląd okien i menu
kontekstowych obsługuje podgląd, zapis, reset i anulowanie. Bez nadpisań
aplikacja zachowuje domyślne kolory i fonty. Geometria uwzględnia metryki
fontów; testy offscreen obejmują skalowanie 100/150/200%. Ręczny odbiór
na Windows/Linux, w tym przenoszenie między monitorami, pozostaje w etapie VII.

## Zakres i kontrakt zachowania

- Dla panelu: tło, zwykły tekst, rozmiar czcionki, podgląd i reset.
- Jeden edytor dostępny z Opcje > Wygląd okien oraz z menu kontekstowego.
- Obecne kolory i fonty pozostają domyślne. Korekty odstępów osi, miejsca
  na podpis Rate i minimalnych szerokości bandmapy działają także bez
  nadpisań, aby tekst nie był ucinany.
- Ustawienia są lokalne dla stanowiska, wspólne dla logów, bez synchronizacji.
- Formularze A/B i obie bandmapy są niezależne, również gdy są ukryte.
- Reset wyglądu nie zmienia dokowania, reset układu nie zmienia wyglądu.
- Pozostaje obecna rodzina czcionek monospaced.
- Poza zakresem: profile/motywy, import/eksport, dowolny QSS, stylowanie
  wszystkich dialogów konfiguracji i natywnych dekoracji systemowych.
- Proponowany zakres edytora: 8–32 pt; potwierdzić podczas odbioru ergonomii.
- Dla formularza oddzielne rozmiary znaku, wymiany i pozostałego tekstu.

## I. Rejestr i wartości domyślne

1. Utworzyć rejestr paneli z trwałymi identyfikatorami, tłumaczonymi nazwami
   i bezpośrednimi powiązaniami do widgetów głównych.
2. Nie używać tłumaczonych tytułów jako kluczy ani zakładać unikalności
   `objectName` (oba formularze używają `entryPanel`).
3. Zebrać domyślne kolory i fonty; odróżnić zwykły tekst, nagłówki,
   zaznaczenie i kolory znaczeniowe. Wartości zależne od stylu systemowego
   pozostają zależne od stylu, nie zastępuje się ich arbitralnym kolorem.
4. Uwzględnić rozmiary różnych części formularza i elementy własnego rysowania.
5. Nie dodawać jeszcze odczytu/zapisu preferencji ani edytora.

| Identyfikator | Element |
|---|---|
| `recentQsos` | tabela ostatnich QSO |
| `entryA`, `entryB` | formularze QSO A/B |
| `bandmapA` | dodatkowa bandmapa Radio A |
| `bandmapB` | główna bandmapa; w SO1R obsługuje aktywne radio |
| `checkCall` | macierz Check callsign |
| `checkPartial` | Check partial |
| `neededSummary` | Needed QSO / Mult |
| `summary` | Summary |
| `rate` | Rate |
| `cluster` | DX Cluster announcements |
| `contestInfo` | informacje o zawodach |
| `greyline` | Greyline |
| `networkStations` | stacje sieciowe |
| `cwInput` | okno nadawania CW |
| `topStatus` | górny pasek wyniku |

Odbiór: kompletne i unikalne ID, oddzielne A/B, nazwy niezależne od danych
bieżącego logu, brak zmiany wyglądu i ustawień trwałych.

### Realizacja etapu I

- `include/logger/ui/appearance_panel.h`: metadane panelu, bez modelu
  preferencji użytkownika. `QPointer` zabezpiecza odwołania do widgetów.
- `MainWindow::appearancePanels()`: rejestr 16 paneli tylko do odczytu.
- Nazwy źródłowe są oznaczone do ekstrakcji tłumaczeń; `displayName()`
  tłumaczy je przy odczycie, także po zmianie języka w działającej aplikacji.
- `defaultColors` i `defaultFonts` mają stabilne, nietłumaczone klucze ról.
  Obecność klucza określa zinwentaryzowaną rolę danego panelu. Nie są to
  jeszcze klucze zapisanych preferencji ani lista opcji gotowego edytora.
- Zwykłe tło/tekst i fonty są odczytywane z wypolerowanych widgetów,
  z zachowaniem fontów systemowych tam, gdzie nie ma jawnego ustawienia.
- Role znaczeniowe opisują dotychczasowe QSS, kolory elementów i własne
  rysowanie. Pozostają również w dotychczasowych miejscach użycia:
  przełączenie ich na wspólne źródło nastąpi w etapach III–IV.
- Formularze: osobne fonty znaku, wymiany nadawanej/odbieranej, nagłówka,
  podpisów i informacji; osobne kolory pól, fokusu i znaczników stanu.
- Tabele/listy: nagłówki, zaznaczenie i właściwe dla panelu stany.
  Summary obejmuje również TOTAL i wynik końcowy.
- Bandmapy, Rate i Greyline obejmują oddzielne role własnego rysowania;
  nie utożsamia się koloru całej mapy z kolorem jej opisów.
- Dwa testy UI sprawdzają kompletność/powiązania paneli, ich niezależność
  po włączeniu SO2V, zmianę języka, odtworzenie okna, zgodność fontów/palet
  oraz rzeczywistych kolorów duplikatu i nieważnego QSO.

### Weryfikacja etapu I (2026-12-03)

- Zbudowano `ui_tests` i `contest_logger` przez preset `debug` w WSL.
- Nowe testy i bezpośrednie regresje: **9 passed, 0 failed**
  (łącznie z init/cleanup i dwoma wariantami testu mnożników).
- Pełny przebieg `ui_tests`: **87 passed, 6 failed**. Wszystkie sześć
  niepowodzeń odtworzono także po tymczasowym wyłączeniu wywołania
  `registerAppearancePanels()`, a następnie przywrócono rejestrację
  i ponownie uruchomiono testy ukierunkowane. Są poza zakresem etapu I:
  - `bandmapNewMultiplierFilterAndMatrixUpdate`;
  - `neededSummaryCountsNewQsosAndMultipliers`;
  - `bandmapBlacklistAndAggregatesSpotSources`;
  - `callCompletionUsesLoggedCallsWithoutReplacingInput`;
  - `editDialogValidatesAndSaves`;
  - `openLogActionOpensIndependentFile`.
- `git diff --check`: bez błędów.
- Nie wykonywano odbioru wizualnego Windows/Linux ani testów skalowania
  DPI; te czynności pozostają częścią etapów VI–VII.

## II. Model i zapis

1. Dodać niewielki moduł `appearance_settings.h/.cpp` w warstwie UI,
   wykorzystujący metadane rejestru; bez biblioteki motywów.
2. Przechowywać tylko nadpisania użytkownika. Brak klucza oznacza domyślną
   wartość, a reset usuwa nadpisanie.
3. Użyć `QSettings`, nie SQLite ani `LogSettings`.
4. Przykładowe klucze:

   ```text
   ui/appearance/summary/background
   ui/appearance/summary/foreground
   ui/appearance/summary/fontPointSize
   ui/appearance/entryA/callsignPointSize
   ui/appearance/entryA/receivedExchangePointSize
   ui/appearance/checkPartial/dupeForeground
   ```

5. Walidować kolory, typy i zakres rozmiaru; uszkodzone wartości zastępować
   domyślnymi z komunikatem diagnostycznym.
6. Zapisywać z `sync()` i sprawdzeniem `status()`; błąd pokazać użytkownikowi.
   Nie zgłaszać sukcesu i nie zamykać edytora po nieudanym zapisie.
7. Nie przywracać starego `ui/colorPalette`.

Odbiór: zapis/odczyt/reset i jawne błędy, bez migracji bazy/protokołu.

### Realizacja etapu II

- `include/logger/ui/appearance_settings.h` i `src/ui/appearance_settings.cpp`
  w `logger_ui`: model `PanelAppearanceOverrides`, mapa `AppearanceOverrides`,
  odczyt/zapis i obliczanie efektywnego wyglądu.
- Nadpisania kolorów są typu `QColor`, rozmiary fontów typu `int`.
  Domyślne fonty pozostają w metadanych. Resolver zachowuje ich rodzinę
  i atrybuty, zmieniając wyłącznie wybrane rozmiary w zakresie 8–32 pt.
- Kolory zapisywane jako `#AARRGGBB`, z zachowaniem kanału alfa.
  Klucz rozmiaru roli `text` to `fontPointSize`; dla innych ról
  `<role>PointSize` (np. `callsignPointSize`, `sentExchangePointSize`,
  `receivedExchangePointSize`). ID i role są niezależne od języka.
- Usunięcie pojedynczej roli/panelu lub wyczyszczenie mapy to reset.
  Zapis zastępuje tylko przestrzeń `ui/appearance`, więc usuwa nieobecne
  nadpisania, pozostawiając układ okien i inne ustawienia.
- Odczyt pomija uszkodzone/nieznane wpisy z diagnostyką dla każdego klucza;
  zachowuje poprawne nadpisania i nie naprawia ani nie usuwa wpisów.
  Brak nadpisania jest
  rozwiązywany przez wartości domyślne rejestru.
- Rozmiary bool, zmiennoprzecinkowe, ułamkowe, przekraczające zakres i
  przepełniające `int` są odrzucane. Zapis waliduje całą mapę przed zmianą.
- Fatalny błąd odczytu nie podmienia wyjściowego modelu. Błąd dostępu/zapisu
  zwraca `false` i przetłumaczony komunikat, po sprawdzeniu `status()`.
  API wymaga `QSettings` w grupie głównej. Nie obiecuje transakcyjności
  `QSettings` w razie awarii zapisu.
- Nie dodano automatycznego wczytywania przy starcie, nakładania stylów ani
  dialogów; integracja i pokazywanie komunikatów w GUI pozostają w etapach III–V.

### Weryfikacja etapu II (2026-12-03)

- Zbudowano `ui_tests` i `contest_logger` przez preset `debug` w WSL.
- Testy ukierunkowane: **24 passed, 0 failed** (z init/cleanup).
  Obejmują zapis/odczyt i reset, 12 wariantów błędnych wpisów, odrzucanie
  niepoprawnego modelu przed zapisem, fatalne błędy odczytu/zapisu,
  zachowanie alfa, niezależność A/B i nienaruszanie ustawień spoza wyglądu.
- Resolver zachowuje atrybuty fontów i nie modyfikuje widgetów.
  Dodatkowe regresje obejmują rejestr paneli, zmianę języka, brak starej
  globalnej palety, osobne mnożniki CQ WW/IARU i dopisanie QSO.
- Błędy I/O są testowane na osobnych plikach tymczasowych; blokadę zapisu
  wywołuje zwykły plik w miejscu katalogu, niezależnie od uprawnień użytkownika.
- `git diff --check`: bez błędów.
- Nie uruchamiano ponownie pełnego zestawu UI. Sześć znanych niepowodzeń
  opisanych przy etapie I pozostaje poza zakresem tej zmiany.

## III. Stosowanie wyglądu

1. Zintegrować wartości z `dxlogStyleSheet()`, pozostawiając reguły układu.
2. Obsłużyć tło panelu, viewport, pustą część tabeli, nagłówki i narożnik.
3. Ograniczyć selektory do panelu; usunąć tylko kolidujące lokalne nadpisania.
4. Ustawić role `QPalette` używane przez własne `paintEvent`.
5. Zachować różne rozmiary i pogrubienia, nie ustawiać bezwarunkowo jednej
   czcionki wszystkim potomkom.
6. Włączyć ustawienia w tworzenie pól po zmianie zawodów i przyrostowe
   aktualizacje QSO, Check partial, bandmap, Summary i Rate.
7. Zwykłe wpisy mają korzystać z podstawowego koloru tekstu panelu,
   zamiast wymuszać np. biały przy każdym odświeżeniu.

Odbiór: wygląd pozostaje po nowym QSO, spocie, zmianie pasma i zawodów.

### Realizacja etapu III

- `appearance_style.h/.cpp`: QSS ograniczony przez `appearancePanelId`,
  obejmujący tło, zwykły tekst, viewport, nagłówki i narożniki tabel,
  formularze, wynik Summary i komunikaty CW. Nie zmienia reguł dokowania.
- Start aplikacji wczytuje preferencje po rejestracji paneli, przed
  wczytaniem danych. Nieprawidłowe wpisy są raportowane w logu i przez
  15 sekund na pasku stanu; poprawne wpisy nadal obowiązują.
- `MainWindow::applyAppearanceOverrides()` waliduje całą mapę przed
  zmianą, stosuje tylko zmienione panele i nie zapisuje preferencji.
  Pusta mapa przywraca domyślne fonty, kolory oraz brak lokalnego QSS.
- Jawne powiązania widgetów z rolami fontów zachowują rodzinę,
  pogrubienia i osobne rozmiary znaku, wymiany, podpisów i nagłówków.
  Bazowy rozmiar obejmuje także role o takim samym domyślnym rozmiarze
  i tekst własnego rysowania; osobne nadpisanie roli ma pierwszeństwo.
- Tło bazowe obejmuje tło osi/wykresu i zgodne domyślnie nagłówki.
  Kolor zwykłego tekstu obejmuje też zwykłe szczegóły i opisy osi/wykresu.
  Kolory znaczeniowe pozostają oddzielne.
- Własne `paintEvent` Greyline, osi bandmap i Rate korzystają z map
  rozwiązanych ról kolorów, zamiast polegać wyłącznie na `QPalette`.
  Pozwala to zachować odrębne warstwy mapy, linie i słupki wykresu.
- Elementy list/tabel pamiętają role wyglądu. Można je przemalować bez
  odtwarzania QSO, list spotów i punktacji; odświeżenia tworzą kolejne
  elementy z aktualnymi rolami. Zachowane są wpisywany znak, pozycja
  kursora, wybrany element i jego tożsamość.
- Przebudowywane pola wymiany dostają aktualne fonty i szerokości;
  wysokości wierszy uwzględniają zmianę fontu. Pełny odbiór geometrii,
  podpisów osi i DPI pozostaje w etapie VI.
- Nie dodano edytora ani ostrzegania o kontraście. Zmiana wyglądu nie
  zapisuje QSO, nie przelicza wyniku i nie zmienia protokołu sieciowego.

### Weryfikacja etapu III

- Zbudowano `ui_tests` i `contest_logger` przez preset `debug` w WSL.
- Testy ukierunkowane: **29 passed, 0 failed** (z init/cleanup).
  Cztery nowe testy integracyjne obejmują start i diagnostykę, wszystkie
  16 paneli, niezależność A/B, przebudowę formularza, dopisanie QSO,
  odświeżenia Check partial, bandmapy, clustera i Summary, odłączenie
  docka, zmianę/reset bez utraty danych oraz piksele renderowanych map
  i wykresu. Regresje obejmują również log z 2000 QSO.
- Pełny przebieg UI: **106 passed, 6 failed**. Niepowodzenia to te same
  sześć testów odtworzonych bez integracji wyglądu w etapie I; nie doszły
  nowe błędy.
- Testy GUI działają w trybie `offscreen`; nie zastępują ręcznego odbioru
  wyglądu na Windows/Linux i różnych ustawieniach DPI w etapach VI–VII.

## IV. Role znaczeniowe i kontrast

- Check partial/bandmapy: duplikat, zaliczony znak, nowy mnożnik.
- Log: nieważne QSO i zaznaczenie.
- Summary: aktywne pasmo, TOTAL, wynik końcowy.
- Formularze: aktywność, fokus, DUPE, NEW MULT.
- Inne: nagłówki i ostrzeżenia odpowiednie dla panelu.

Udostępnić role w sekcji Zaawansowane tylko tam, gdzie mają zastosowanie.
Zachować czytelność zaznaczenia także przy kolorach znaczeniowych,
przekreślenie nieważnego QSO i tekstowe oznaczenia ostrzeżeń.
Ostrzegać o kontraście zwykłego tekstu poniżej 4,5:1 bez blokowania wyboru.
Nie przemalowywać wszystkich warstw mapy lub słupków wykresu podstawowym
kolorem tekstu; są to oddzielne role własnego rysowania.

Granica etapów: etap IV przygotowuje tłumaczone metadane dostępnych ról,
stosowanie stanów i nieblokującą diagnostykę kontrastu. Sekcja
Zaawansowane w samym dialogu powstaje razem z edytorem w etapie V.
Nie należy dodawać osobnego, tymczasowego edytora w etapie IV.

### Realizacja etapu IV

- `AppearancePanel::colorRoles()` udostępnia uporządkowane, tłumaczone
  opisy wyłącznie ról obsługiwanych przez dany panel. Tło i zwykły tekst
  są podstawowe, pozostałe role są oznaczone jako zaawansowane dla edytora
  z etapu V. Klucze istniejących preferencji pozostają niezmienione.
- Nazwy ról Check callsign uwzględniają historyczne mapowanie:
  `workedForeground`/`workedBackground` oznaczają nowy mnożnik,
  a `multiplierForeground` — znak zaliczony na innym paśmie/emisji.
  Nie przemianowano zapisanych kluczy.
- Dodano brakującą rolę formularza `workedBandForeground`: znacznik
  zaliczonego bieżącego pasma korzysta z preferencji także po zmianie
  wyglądu w trakcie pracy, bez ponownego odpytywania logu.
- Lokalne reguły `::item:selected` mają pierwszeństwo przed semantycznymi
  pędzlami elementów oraz starymi regułami clustera. Zaznaczenie zachowuje
  własną parę kolorów także bez fokusu, nie usuwając przekreślenia
  nieważnego QSO ani jego podstawowego koloru.
- `appearanceContrastRatio()` oblicza kontrast sRGB z linearyzacją
  składowych i złożeniem alfa tekstu i tła. Pola i własne rysowanie
  uwzględniają powierzchnię panelu pod swoim tłem.
- `appearanceContrastWarnings()` sprawdza zmienione względem domyślnych
  pary zwykłego tekstu, pól/fokusu, wymiany nadawanej, zaznaczenia,
  szczegółów spotów oraz opisów osi/wykresu. Próg wynosi **4,5:1**,
  niezależnie od rozmiaru fontu. Nie jest to pełny audyt wszystkich
  kombinacji kolorów znaczeniowych.
- `MainWindow::appearanceWarnings()` udostępnia diagnostykę przyszłemu
  edytorowi. Nowe ostrzeżenia są logowane i pokazywane przez 15 sekund
  na pasku stanu przy stosowaniu preferencji i po restarcie.
  Nie blokują zastosowania ani zapisu i nie zmieniają wybranych kolorów.
  Powtórzenie tych samych ostrzeżeń nie generuje kolejnego komunikatu;
  reset usuwa własny komunikat i nie wyświetla opóźnionego, nieaktualnego
  ostrzeżenia.
- Zachowano teksty DUPE/NEW MULT, kursywę zaliczonych spotów,
  przekreślenie nieważnych QSO, oddzielne warstwy Greyline i słupki Rate.
  Nie dodano edytora, migracji bazy ani synchronizacji wyglądu.

### Weryfikacja etapu IV

- Zbudowano `ui_tests` i `contest_logger` przez preset `debug` w WSL.
- Testy ukierunkowane: **40 passed, 0 failed** (z init/cleanup).
- Pełny przebieg UI po końcowym uzupełnieniu obsługi przezroczystych pól:
  **117 passed, 6 failed**. To te same sześć niepowodzeń opisanych
  i odtworzonych bez integracji wyglądu w etapie I.
- Nowe testy obejmują kompletność i tłumaczenia metadanych ról,
  osiem wariantów liczbowych kontrastu (w tym okolice progu i alfa),
  nieblokujący zapis/restart, tło przezroczystego pola, reset przed
  emisją komunikatu oraz przejścia DUPE/NEW MULT/zaliczony na innym paśmie.
- Testy pikseli potwierdzają kolory zaznaczenia nieważnego QSO
  z fokusem i bez niego, zaznaczenie clustera, kolor zaliczonego pasma,
  oddzielne kolory lądu/oceanu i słupków wykresu.
- Odbiór wizualny na Windows/Linux i różnych DPI pozostaje w VI–VII.

## V. Edytor i cykl zatwierdzania

Dodać `appearance_dialog.h/.cpp`: lista paneli, kolory, rozmiary, opcje
zaawansowane, podgląd oraz Domyślne dla okna / Domyślne dla wszystkich.
Rozszerzyć istniejące menu kontekstowe zamiast zastępować operacje QSO,
spotów i edycji tekstu.

- Otwarcie: kopia ostatnio zatwierdzonych ustawień.
- Zmiana: podgląd rzeczywistych paneli, bez zapisu.
- Zmiana wybranego panelu: zachowanie roboczych zmian pozostałych paneli.
- Zastosuj: zapis wszystkich zmian i nowy punkt powrotu.
- OK: zapis i zamknięcie wyłącznie po sukcesie.
- Anuluj, Escape, krzyżyk: powrót do ostatnio zatwierdzonego stanu.
- Reset: zmiana robocza, również podlegająca anulowaniu.
- Odświeżenia danych przy otwartym edytorze: korzystają ze stanu podglądu.

Odbiór: brak przypadkowego zapisu i poprawne anulowanie zmian wielu paneli.

### Realizacja etapu V

- `appearance_dialog.h/.cpp`: jeden niemodalny edytor 16 paneli, lista
  paneli, podstawowe kolory i fonty 8–32 pt oraz rozwijane Zaawansowane
  z właściwymi dla panelu rolami. Lista i formularz są przewijane;
  początkowy rozmiar okna uwzględnia dostępny obszar ekranu.
- Dostęp z Opcje > Wygląd okien oraz menu kontekstowego panelu.
  Menu pól tekstowych zachowują standardowe operacje (np. Kopiuj/Wklej),
  a menu QSO zachowuje edycję, unieważnienie/przywrócenie i usuwanie.
  Nowe pola wymiany po zmianie zawodów dostają tę samą obsługę.
  Kolejne otwarcie aktywuje istniejący edytor i wskazany panel.
- `m_committed` i `m_draft` są oddzielnymi kopiami aktualnych nadpisań.
  Zmiany w wielu panelach pozostają w modelu roboczym po przełączaniu
  listy. Podgląd korzysta z istniejącego API bez zapisu preferencji.
  Aktualizują się również dziedziczone wartości kontrolek.
- Paleta kolorów obsługuje alfa i podgląd podczas zmiany koloru,
  nie dopiero po zamknięciu palety. Anulowanie samej palety przywraca
  wcześniejszy model roboczy, w tym brak jawnego nadpisania.
- Zastosuj zapisuje cały model roboczy i ustanawia nowy punkt powrotu.
  OK zamyka dopiero po sukcesie zapisu. Anuluj, Escape i krzyżyk wracają
  do ostatniego zatwierdzenia, nie zawsze do stanu z otwarcia.
  Zamknięcie głównego okna również anuluje niezapisany podgląd.
- Domyślne są dostępne dla roli, wybranego panelu i wszystkich paneli.
  Usuwają nadpisania w modelu roboczym, więc również podlegają anulowaniu;
  nie zmieniają dokowania. Role bez własnego nadpisania mogą dziedziczyć
  bazowy kolor/rozmiar panelu.
- Nieprawidłowy tekst koloru jest zachowany i zgłaszany w edytorze;
  blokuje OK/Zastosuj i przełączenie panelu do czasu poprawienia lub
  resetu. Anulowanie jest nadal dostępne. Ostrzeżenia kontrastu mają
  osobne przewijane pole i nie blokują zapisu.
- Błąd zapisu pozostawia okno otwarte i nie przesuwa punktu powrotu.
  Ponowna próba używa nowego `QSettings`, aby wcześniejszy status błędu
  nie blokował zapisu po naprawieniu dostępu. Zachowano ograniczenia
  transakcyjności QSettings opisane w etapie II.
- Polskie napisy aktualizują się również w otwartym edytorze, bez utraty
  modelu roboczego, wybranego panelu i stanu sekcji Zaawansowane.
- Poprawiono rejestrację źródeł CMake: usunięto powtórzenie modułu
  metadanych i dodano go wraz z dialogiem do ekstrakcji tłumaczeń.

### Weryfikacja etapu V

- Zbudowano `ui_tests` i `contest_logger` przez preset `debug` w WSL.
- Testy ukierunkowane: **48 passed, 0 failed** (z init/cleanup).
- Pełny przebieg UI po uzupełnieniu podglądu palety i testu zachowania
  pływającego docka: **125 passed, 6 failed**. Niepowodzenia to te same
  sześć testów opisanych i odtworzonych bez integracji wyglądu w etapie I.
- Nowe przypadki obejmują Anuluj/Escape/krzyżyk/zamknięcie głównego okna,
  brak zapisu podczas podglądu, QSO zapisane przy otwartym edytorze,
  Zastosuj i ponowne Anuluj, reset roli/panelu/wszystkich, restart,
  zachowanie pływającego docka, niepoprawne kolory, błąd zapisu i retry,
  standardowe kopiowanie, menu QSO i dynamicznych pól, alfa, podgląd
  i anulowanie palety oraz zmianę języka.
- Odbiór wizualny na Windows/Linux, geometria wszystkich paneli przy
  granicznych fontach i DPI 100/150/200% nadal wymagają etapu VI–VII.

## VI. Geometria i wydajność

Przeliczać wysokości wierszy/nagłówków, szerokości pól, minimalne rozmiary
etykiet, opisy i hit-testing osi bandmapy oraz miejsce na podpisy Rate.
Aktualizować tylko zmieniony panel, również pływający i okno CW.
Zachować fokus, wpisane dane, przewinięcie i zaznaczenie.
Nie przeliczać punktacji, nie przeładowywać QSO z bazy i nie dopasowywać
wszystkich kolumn do wszystkich rekordów przy każdym ruchu kontrolki.
Przy dużych fontach dozwolone jest przewijanie, nie nakładanie tekstów.

### Stan realizacji etapu VI

- Wiersze tabel uwzględniają największy używany font elementów, także
  niezależne role nieważnego QSO i zaliczonego spotu. Przy 8 pt zmniejsza
  się również minimalna wysokość sekcji, zamiast pozostawiać większe
  ograniczenie stylu. Nagłówki korzystają z własnego fontu.
- Szerokości kolumn zmieniają się według metryk fontów i nagłówków,
  bez przeglądania wszystkich rekordów przez `resizeColumnsToContents()`
  podczas podglądu. Minima uwzględniają także nagłówki utworzone po
  wczytaniu preferencji, zmianie zawodów lub języka.
- Bandmapy wyznaczają szerokości czterech kolumn z dostępnego miejsca,
  metryk nagłówków i typowych wartości. Reagują na zmianę viewportu,
  również po przesunięciu granicy docka i w oknie pływającym.
- Pola wymiany uwzględniają metryki fontu, marginesy i obramowanie stylu.
  Selektory pasma/trybu, znak, informacja o korespondencie i oznaczenia
  stanu mają minima zależne od fontu, bez przebudowy formularza.
- Kontenery paneli, formularze i CW otrzymują przewijanie po powiększeniu
  fontów. Powstają podczas rejestracji, bez przepinania widgetów podczas
  podglądu i bez zmiany stabilnych korzeni paneli. Domyślne fonty
  dziedziczone przez nagłówki są zachowywane również po dodaniu viewportu.
  Tabele używają własnych pasków przewijania, także Summary przy dużych
  fontach; reset przywraca wcześniejszą politykę pasków.
- Oś bandmapy rezerwuje miejsce na tytuł, podpisy częstotliwości,
  pełną szerokość znaków i wyróżnienie pogrubieniem. Liczba podziałek
  oraz dostępnych kolumn etykiet zależy od metryk i miejsca.
  Wspólny układ prostokątów obsługuje rysowanie, kliknięcia i tooltipy:
  dwie stacje o tej samej częstotliwości można wskazać przez ich własne
  etykiety. Przy braku miejsca część etykiet jest pomijana, nie nakładana;
  znaczniki pozostają widoczne. Zoom i wybór stacji są zachowywane.
- Podpis Rate zawija się w wydzielonym obszarze; minimalna wysokość
  uwzględnia cały podpis i co najmniej 32 logiczne piksele na słupki.
- Podgląd nie ustawia ponownie identycznego QSS/fontu i zmienia pędzle
  oraz fonty elementów tylko dla zmienionych ról. Sam kolor nie skaluje
  kolumn ani wierszy. Identyczny model jest pomijany.
- Przewinięcie jest odtwarzane po całej zmianie i ułożeniu rodziców,
  również gdy powiększony formularz zmienia wysokość tabeli logu.
  Zachowane są dolny koniec logu, kotwica zawijanej listy Check partial,
  zaznaczenie, tożsamość elementów, fokus, tekst, kursor i zakres zaznaczenia
  pól. Nie ma ponownego odczytu QSO ani naliczania punktacji.
- Pozostawiono bezpośredni podgląd zamiast dodawać opóźnienie/debounce:
  zmierzona seria zmian mieści się z dużym zapasem w teście wydajności,
  a Zastosuj/Anuluj nie wymagają opróżniania oczekujących zmian.

### Weryfikacja etapu VI

- Build `ui_tests` i `contest_logger`: poprawny w WSL/Qt 6.
- Nowe przypadki przy 8/32 pt obejmują wszystkie role 16 paneli,
  pływający Summary, ukryty formularz B, przewijanie formularza i CW,
  niezależnie większy font nagłówka/nieważnego QSO, restart oraz CQ WW
  z dynamicznymi kolumnami mnożników.
- Test własnego rysowania sprawdza piksele słupków i podpisu Rate,
  brak ich nakładania, kliknięcia/dwuklik etykiet stacji o jednakowej
  częstotliwości oraz zachowanie zoomu po zmianie fontu.
- Test około 2000 QSO (1000 widocznych wierszy) sprawdza niezmienność
  danych modelu przy zmianie samego zaznaczenia, brak resetu modelu
  i zapisów SQLite, tożsamość elementów, wynik, fokus, kursor,
  zaznaczony tekst, przewinięcie i dolny koniec tabeli oraz kotwicę
  listy Check partial po zmianie układu.
- Pomiar lokalny: **32 zmiany koloru + 6 zmian fontu: 231 ms**
  (próg regresji **5000 ms**); dodawanie QSO: średnio **20,85 ms**,
  najgorzej **25 ms**. To pomiar konkretnego środowiska, nie gwarancja
  czasu na każdym komputerze.
- Pełne UI przy `QT_SCALE_FACTOR=1`: **129 passed, 6 failed**.
  Niepowodzenia to wyłącznie sześć wcześniejszych problemów z etapu I.
- Osobne procesy offscreen przy `QT_SCALE_FACTOR=1.5` oraz `2`:
  po **14 passed, 0 failed** dla geometrii, własnego rysowania,
  stanu, edytora, restartu i wydajności.
- Testy offscreen nie zastępują ręcznego odbioru natywnych dekoracji,
  wszystkich układów SO1R/SO2V/SO2R, realnych ekranów i zmiany DPI
  podczas przenoszenia okna. Pozostaje to w etapie VII.

## VII. Testy i odbiór

Rozszerzać istniejące `tests/test_main_window_ui.cpp` i izolowane QSettings.

1. Niezależność paneli oraz A/B.
2. Trwałość po restarcie i zmianie logu.
3. Podgląd, Anuluj, Zastosuj, dalsza zmiana i ponowne Anuluj.
4. Reset jednego/wszystkich paneli bez zmiany dokowania.
5. Aktualizacja QSO, spotów i przebudowa formularza bez utraty ustawień.
6. Duplikat, mnożnik, nieważne QSO i zaznaczenie.
7. Niepoprawne kolory, rozmiary i błąd zapisu.
8. Geometria przy dużych fontach.
9. Polskie nazwy i niezmienność ID po zmianie języka.
10. Zachowanie braku starego menu globalnej palety.

Najpierw nowe testy i bezpośrednie regresje, potem pełne `ui_tests`.
Nie dodawać nowego frameworka. Odbiór ręczny: Windows/Linux, DPI 100/150/200%,
fonty graniczne, tła jasne/ciemne, docki pływające/ukryte, SO1R/SO2V/SO2R,
CQ WW i IARU z osobnymi kolumnami mnożników.

### Stan realizacji etapu VII

Automatyczna część jest ukończona. Rozszerzono istniejące testy Qt Test,
bez nowego frameworka i bez zmiany sześciu wcześniejszych, niezwiązanych
niepowodzeń.

| Wymaganie | Pokrycie automatyczne |
|---|---|
| 1. Niezależność paneli/A/B | `appearanceOperatingModesKeepIndependentPanels`: SO1R/SO2V/SO2R, jasne i ciemne tła, przeciwne fonty 8/32 pt formularzy i bandmap A/B; także ukryty B, pływający Summary i ukryty Cluster. |
| 2. Restart i zmiana logu | `appearanceSurvivesLogFileChanges`: dwa niezależne pliki SQLite, zmiana profilu Serial Sprint/CQ WW przy otwartym edytorze, zachowanie roboczego podglądu, anulowanie, restart i reset układu. `newLogActionCreatesLogWithStationCallsign` sprawdza także brak lokalnych preferencji w ustawieniach nowego logu. |
| 3. Podgląd i punkt powrotu | `appearanceEditorPreviewAndCancel`, `appearanceEditorApplyResetAndAccept`: Anuluj/Escape/X, Zastosuj, dalsze zmiany i powrót do ostatnio zatwierdzonych wartości. |
| 4. Resety | Testy edytora i trybów pracy sprawdzają reset panelu/wszystkich bez zmiany dokowania, widoczności i tekstu CW; test zmiany plików sprawdza również reset dokowania bez zmiany wyglądu. |
| 5. Odświeżanie danych | `appearancePreferencesLoadAndSurviveRebuilds`, `appearanceCanBeAppliedAndResetWithoutReloadingData` oraz nowe przypadki zmiany plików i punktacji: QSO, spoty, dynamiczne pola i nagłówki zachowują ustawienia. |
| 6. Stany znaczeniowe | `appearanceSemanticStatesAndSelection`, `appearanceColorsReachCustomPainters`: duplikat, nowy mnożnik, nieważne QSO, zaliczony spot i zaznaczenie. |
| 7. Walidacja i błędy | `appearanceSettingsRejectsInvalidStoredValues`, `appearanceSettingsRejectsInvalidOverrides`, `appearanceSettingsReportsStorageErrors`, `appearanceEditorValidationAndWriteFailure` oraz raportowanie niepoprawnych preferencji przy starcie. |
| 8. Geometria i wydajność | `appearanceGeometryAtFontLimits`, `appearancePainterGeometryAndHitTesting`, `scoreSummarySeparatesMultiplierDefinitions` (CQ WW/IARU także przy 32 pt), `loggingStaysFastWithTwoThousandQsos` (próg serii podglądu 5000 ms, zachowanie modelu i brak zapisów SQLite). |
| 9. Język i stabilne ID | `appearanceRegistryTracksIndependentPanelsAndLanguage`, `appearanceRolesAreApplicableAndTranslated`, `appearanceEditorPickerAndLanguage`. |
| 10. Usunięta globalna paleta | `colorPaletteOptionIsRemoved`. |

Testy wykryły i doprowadziły do poprawienia dwóch problemów:

- Po zmianie profilu dynamiczne nagłówki Summary w IARU przy 32 pt mogły
  pozostać węższe od obliczonego minimum. Aktualizacja minimum jawnie
  powiększa istniejące sekcje nagłówka; nie przegląda rekordów QSO.
- Reset układu z dużymi fontami mógł zakończyć się SIGSEGV w Qt podczas
  ponownego dzielenia wcześniej usuniętych doków. Teraz przywraca zapisany
  przy budowie okna stan domyślnego dokowania przez `restoreState()`,
  zamiast usuwać i ponownie dzielić wszystkie docki. Wygląd pozostaje
  niezależny; błąd odtworzenia układu ma jawny komunikat.

### Wyniki automatycznej weryfikacji etapu VII

Środowisko: Linux w WSL, Qt 6.10.2, GCC 15.2, platforma Qt `offscreen`.

- Build `ui_tests` i `contest_logger`: poprawny.
- Wszystkie testy appearance oraz bezpośrednio związane testy palety,
  punktacji, tworzenia logu i wydajności, w osobnych procesach dla
  `QT_SCALE_FACTOR=1`, `1.5`, `2`: za każdym razem **60 passed, 0 failed**.
- Ten sam zestaw z AddressSanitizer przy skali 1:
  **60 passed, 0 failed**, bez raportów błędów pamięci;
  sprawdzanie wycieków wyłączone (`detect_leaks=0`).
- Przypadek zmiany plików/restartu/resetu układu: dodatkowo osiem kolejnych
  poprawnych uruchomień zwykłego buildu, bez sanitizera.
- Pełne UI przy skali 1: **138 passed, 6 failed**. Niepowodzenia pozostają
  takie jak przed wdrożeniem wyglądu: `bandmapNewMultiplierFilterAndMatrixUpdate`,
  `neededSummaryCountsNewQsosAndMultipliers`, `bandmapBlacklistAndAggregatesSpotSources`,
  `callCompletionUsesLoggedCallsWithoutReplacingInput`, `editDialogValidatesAndSaves`,
  `openLogActionOpensIndependentFile`.

### Pozostały odbiór ręczny

Nie wykonano natywnego odbioru Windows ani Linux z widocznym oknem aplikacji.
W tym środowisku nie potwierdzono dostępu do takiego okna; testy offscreen
nie są jego zamiennikiem. Etap VII pozostaje otwarty do wykonania poniższej
macierzy na obu platformach:

- [ ] Ekrany 100/150/200%, fonty 8/32 pt i tła jasne/ciemne: czytelność,
  przewijanie, granice pól, nagłówki, etykiety osi i podpis Rate.
- [ ] SO1R/SO2V/SO2R: osobne A/B, fokus, tekst CW, skróty i podgląd wyglądu.
- [ ] Docki zadokowane, pływające i ukryte: podgląd, reset wyglądu,
  reset układu, zamknięcie i ponowne uruchomienie.
- [ ] CQ WW i IARU: osobne kolumny rodzajów mnożników przy 32 pt,
  przełączenie logu z otwartym edytorem i anulowanie zmian.
- [ ] Przenoszenie między monitorami o różnym DPI, natywne dekoracje,
  obsługa okna wyboru koloru i dialogów plikowych.

## VIII. Integracja i dokumentacja

- `main_window.h/.cpp`: rejestr, integracja ustawień, odświeżanie i geometria.
- `CMakeLists.txt`: nowe źródła w `logger_ui`, ekstrakcja tłumaczeń.
- `translations/contest_logger_pl.ts`: nowe polskie teksty.
- [Instrukcja_obslugi.md](Instrukcja_obslugi.md): obsługa, zapis i reset.
- [Architektura.md](Architektura.md): model i lokalne przechowywanie.
- [FUNKCJONALNOSCI.md](../FUNKCJONALNOSCI.md): tylko ukończone możliwości.
- [TODO.md](../TODO.md): faktyczny postęp i pozostałe rozszerzenia.

### Stan realizacji etapu VIII

- Moduły paneli, ustawień, stylów i edytora są w `logger_ui`;
  źródła i nagłówki tłumaczeń są uwzględnione w CMake.
  GUI i testy UI korzystają z tego samego katalogu QM.
- Audyt ekstrakcji Qt `lupdate`: **127 komunikatów wyglądu**, wszystkie
  mają ukończone polskie tłumaczenia oraz zgodne znaczniki podstawień.
  Nie rozszerzano tej pracy na nieprzetłumaczone części pozostałego GUI.
- Uaktualniono instrukcję, architekturę, instrukcję budowania, README,
  listę funkcji i TODO. Nie zmieniono domyślnych kolorów/fontów,
  formatu logu ani lokalnego formatu preferencji.
- Plan jest dostępny we wbudowanej Pomocy. Dołączono także listę funkcji
  i TODO, aby względne odnośniki z planu działały offline.
  Podręcznik otwiera się według nazwy pliku, niezależnie od kolejności
  dokumentów. Każde przełączenie ustawia właściwy adres źródłowy Markdown.
- Build `ui_tests`, `contest_logger` i `contest_logger_server`: poprawny.
  Ukierunkowane testy pomocy, restartu z polskim katalogiem, rejestru,
  ról i edytora: **7 passed, 0 failed**.
- Test pomocy obejmuje siedem dokumentów, otwarcie planu, względne
  odnośniki do TODO/listy funkcji i powrót do podręcznika. Instalacja
  testowa CMake sprawdza obecność i zgodność dostarczanej dokumentacji.

Ukończenie VIII nie oznacza zamknięcia ręcznej części VII ani
zatwierdzenia wyglądu na wszystkich docelowych ekranach i platformach.

Kolejność techniczna: rejestr → zapis → stosowanie → role znaczeniowe →
geometria → edytor/menu → pełna weryfikacja → dokumentacja.
Implementacja, integracja i dokumentacja są ukończone; ręczny odbiór
edytora i paneli pozostaje w etapie VII.
