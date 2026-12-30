# Funkcjonalności programu

Spis funkcji dostępnych w obecnej wersji Contest Logger. Funkcje wymagające fizycznego radia lub zewnętrznego kontrolera nie są tu traktowane jako zweryfikowane sprzętowo. Ograniczenia i prace do wykonania są zebrane w [TODO.md](TODO.md).

English version: [Program features](FEATURES.md).

## Logowanie i contesty

- Definicje contestów w YAML z walidacją schematu, pól wymiany, zakresów, wzorców i reguł.
- Każdy log to osobny plik SQLite zawierający QSO, definicje zawodów, ustawienia stacji i wymiany, makra CW/ESM oraz kopie używanych danych SCP, CTY i call history. **File → New log...** po wyborze zawodów pyta o nazwę i lokalizację pliku; **File → Open log...** (`Ctrl+O`) wybiera plik z dysku. Nazwa logu odpowiada nazwie pliku, bez automatycznie dopisywanej daty.
- Logowanie QSO z walidacją callsign, dupe-checkiem, numeracją serial odtwarzaną z zapisanych wartości oraz edycją QSO. Opcjonalnie można zapisać dupe; taki kontakt ma 0 punktów i nie przyznaje mnożnika.
- Po wczytaniu logu stan punktacji i indeks znaków są budowane z zapisanych QSO. Nowe, chronologicznie najpóźniejsze QSO rozszerza ten stan przyrostowo zamiast przeliczać całą historię; edycje i zmiany wymagające odtworzenia kolejności przebudowują go. W tabeli wyświetla się do 1000 najnowszych pasujących rekordów.
- Oznaczanie QSO jako nieważnego i przywracanie go z menu kontekstowego. Rekord pozostaje w historii i synchronizacji; nieważne QSO nie wpływa na punktację, mnożniki ani eksport.
- Podpowiedzi callsign z listy Super Check Partial, call history i zalogowanych QSO w panelu Check partial. Kliknięcie wstawia znak; wpisywanie nie podmienia automatycznie tekstu pola.
- Podsumowanie tempa w paśmie i emisji oraz wykres liczby QSO w przedziałach pięciominutowych za ostatnią godzinę.
- Widok **Needed QSO / Mult** zlicza aktualne, różne spoty możliwe do zalogowania i nowe mnożniki per pasmo/emisja; wybór wiersza ustawia filtry bandmapy.
- Bandmapa udostępnia filtry pasma/emisji/kontynentu i nowych mnożników, ukrywanie zaliczonych stacji, nawigację skrótami klawiaturowymi, deduplikację według znaku/pasma/emisji oraz przejście do następnego niezaliczonego mnożnika. Blacklista znaków stacji/spotterów działa przez zapisane ustawienie, ale nie ma obecnie edytora w interfejsie.
- Okno Check callsign pokazuje macierz pasmo × emisja dla wpisanego znaku; `+M` oznacza rozpoznany nowy mnożnik, `M` już zaliczony. Wartości zależne od nieznanej wymiany lub brakujących danych pomocniczych pozostają nierozpoznane.
- Automatyczne kopie bazy z konfigurowalnym odstępem i retencją oraz jawny rollback wersji definicji YAML i pobranych danych pomocniczych.
- Ustawienie **Operating → Allow logging duplicate QSOs** jest domyślnie wyłączone; po włączeniu pozwala zapisywać i edytować dupe bez naliczania punktów ani nowych mnożników.
- Edycja czasu UTC, callsign, częstotliwości, pasma, trybu i wysłanej/odebranej wymiany; po edycji ponownie sprawdzane są reguły i przeliczane wartości.
- Wyszukiwanie logu po znaku lub wymianie oraz filtrowanie pasma, emisji i ważności QSO; domyślna kolejność chronologiczna pozostaje bez zmian, a tabela pokazuje do 1000 najnowszych pasujących rekordów.
- Zachowanie wymian w ustrukturyzowanych polach SQLite, migracja starszych wpisów oraz fallback dla historycznych danych tekstowych.
- Punktacja warunkowa przez `qso_point_rules` i wymagalność pól przez `required_when`.
- Ważenie mnożników zależnie od pasma przez `multiplier_band_weights` (np. profile WAE).
- Widok Summary pokazuje osobne kolumny dla każdego mnożnika z definicji zawodów, gdy jest ich kilka (np. CQ Zone i DXCC w CQ WW); rozdzielenie obejmuje także sumy, górny pasek wyniku i podsumowania Rate. Nie zmienia zasad naliczania wyniku.
- Mnożniki `exchange`, `exchange_prefix`, `prefix`, `dxcc` i `country`; `when` pozwala warunkować mnożnik na pasmo, emisję, wymianę lub metadane CTY, a `exclude` wyklucza encje DXCC/kraju. Dane CTY z `wl_cty.dat` dostarczają kraj, DXCC, kontynent i strefy do reguł punktacji i warunków. Stan mnożników jest odtwarzany z logu i prezentowany w tabeli oraz podsumowaniu.
- Starterowe definicje contestów, m.in. CQ WW, CQ WPX, IARU HF, SP DX, WAG, ARRL DX, ARRL Sweepstakes CW/Phone, EU DX i EU HF Championship. Są to profile startowe, nie certyfikacja zgodności z każdą edycją regulaminu.

## Radio i formularze

- CAT przez Hamlib (radio szeregowe lub rigctld/TCP) oraz backend Mock do pracy i testów bez sprzętu.
- Profile contestów mogą definiować emisję RTTY, ale aplikacja nie zawiera dekodera/modulatora RTTY ani integracji z MMTTY.
- Walidacja konfiguracji Hamlib, jednorazowy test połączenia, zapis/połączenie/rozłączenie, automatyczne łączenie przy starcie oraz monitoring stanu CAT.
- Synchronizacja częstotliwości z pasmem formularza; zmiana trybu z radia nie nadpisuje ręcznego wyboru bez zmiany trybu po stronie radia. Nieaktualny odczyt CAT jest sygnalizowany.
- SO2V: dwa konteksty QSO dla VFO A/B, niezależne częstotliwości i wybór RX focus. Dostępność dual-RX jest sygnalizowana osobno od samego dual-VFO.
- Podstawowe SO2R: dwa niezależne kontrolery CAT, dwa konteksty QSO kierowane do osobnych radii, wybór aktywnego radia, routowanie spotu oraz jawny wybór radia CW.
- Opcjonalny kontroler SO2R OTRSP przez port szeregowy lub TCP: wybór TX/RX, synchronizacja pasma i emisji, mapowanie pasm na wyjścia AUX oraz opcjonalna weryfikacja radia TX przed nadaniem CW. Wymaga sprawdzenia z konkretnym urządzeniem; nie zapewnia bezpośredniego sterowania PTT, audio ani rotatorem.
- Trasowanie CW w SO2V wiąże wiadomość z docelowym VFO; Hamlib dostaje jawne A/B, a cwdaemon blokuje nadawanie na VFO B. Nie potwierdza to rzeczywistego toru RF/PTT na konkretnym radiu.

## CW i obsługa operatorska

- Keyer Hamlib, cwdaemon/UDP i Mock; kolejka wiadomości, ustawianie WPM oraz przerwanie/anulowanie kolejki.
- Integracja ze zmodyfikowanym GTTY przez XML-RPC: dwuklik znaku i kolejnych pól wymiany oraz makra F1–F8. Ograniczenia klasyfikacji, RST i TX opisuje [instrukcja użytkownika](docs/Instrukcja_obslugi.md#gtty--rtty). Integracja MMTTY Engine nie jest zaimplementowana.
- Koniec nadawania potwierdzają cwdaemon, Mock i Hamlib przez nieblokujące odczyty PTT dla backendów z ogólnym `wait_morse`. Niestandardowe callbacki Hamlib korzystają z estymowanego czasu.
- Run i Search & Pounce, zapamiętywanie trybu i przełączenie na S&P po zmianie częstotliwości w Run.
- ESM w CW: osobne, edytowalne sekwencje wiadomości dla Enter w polu Call i poprawnego zapisu QSO; konfiguracja jest zapamiętywana per contest. Domyślne treści odpowiadają F5 i F3.
- Auto CQ powtarza F1 w trybie Run/CW i zatrzymuje się m.in. po wpisaniu callsign, zmianie trybu/emisji, przerwaniu lub utracie keyera.
- Edytowalne wiadomości F1-F8; makra obejmują callsign, znak własny, operatora, WPM, numer serial/NR, wysłaną wymianę i jej pola.
- Nawigacja spotów klawiszami, strojenie aktywnego radia i kopiowanie callsign do formularza.

## DX Cluster i dane pomocnicze

- Wiele równoległych połączeń TCP/Telnet do clusterów i zgodnych lokalnych skimmerów, z ponownym łączeniem i parserem czasu uwzględniającym przejście przez północ. Konfiguracje są zapamiętywane, a źródło każdego spotu widoczne w bandmapie i ogłoszeniach.
- Bandmapa z filtrem pasma, emisji, kontynentu i nowych mnożników, sortowaniem, ukrywaniem zrobionych łączności, wyborem spotu i strojeniem wybranego radia. Powtórzenia znaku/pasma zwijane są w bandmapie do najnowszego spotu; panel ogłoszeń zachowuje wpisy z każdego źródła.
- Spoty są przechowywane w SQLite i automatycznie usuwane po 24 godzinach, bez limitu liczby aktualnych rekordów.
- Import call history CSV/TXT, `master.cpy` i `wl_cty.dat`; walidacja danych, zapamiętanie ścieżek, sprawdzanie częściowych znaków, podpowiedzi wymiany i lookup CTY.

## Eksport, kopie i interfejs

- Eksport logu do ADIF i Cabrillo z walidacją przed zapisem atomowym.
- Opcjonalna publikacja wyniku CQ WW i CQ WPX do Contest Online ScoreBoard przez HTTPS, z domyślnie wyłączoną wysyłką, statusem i ponawianiem; hasło przechowuje systemowy magazyn sekretów.
- Kopie zapasowe SQLite, kontrola integralności oraz odtwarzanie zweryfikowanej kopii.
- Lokalny audyt utworzenia, edycji, unieważnienia i usunięcia QSO. **Operating → Undo last QSO change** przywraca poprzedni stan jako nową wersję i wpis outboxa; ograniczenia opisuje [instrukcja użytkownika](docs/Instrukcja_obslugi.md).
- Układ operatorski z formularzami QSO, tabelą logu i panelami bandmapy, CW oraz informacji contestu; panele można zarządzać z menu, a ich układ jest zapamiętywany.
- Dwa panele wejściowe dla SO2V/SO2R, obsługa klawiatury i wskaźniki dupe/mult.
- **Opcje → Wygląd okien...** i menu kontekstowe otwierają wspólny edytor 16 paneli, niezależnie dla A/B. Kolory (także alfa), fonty 8–32 pkt i role Zaawansowane mają podgląd na żywo, Zastosuj/OK/Anuluj i reset roli/panelu/wszystkich. Preferencje są lokalne w QSettings, nie zmieniają danych QSO ani dokowania i pozostają po odświeżeniu danych oraz zmianie zawodów. Zmiana pliku logu zachowuje także roboczy podgląd otwartego edytora; preferencje nie trafiają do pliku logu. Geometria uwzględnia fonty, duże panele/formularze/CW można przewijać, etykiety osi bandmapy mają wspólny układ z hit-testingiem, a podpis Rate nie nakłada się na słupki. Zmiany zachowują fokus, dane pól, zaznaczenie i przewinięcie, bez ponownego naliczania punktów. Błąd zapisu nie zamyka edytora. Fonty 8/32 pkt, skala 100/150/200%, niezależność A/B w SO1R/SO2V/SO2R i CQ WW/IARU mają testy offscreen; pozostaje ręczny odbiór na Windows/Linux. Szczegóły: [instrukcja użytkownika](docs/Instrukcja_obslugi.md#indywidualny-wygląd-paneli--stan-wdrożenia).
- Oddzielne role kolorów znaczeniowych zachowują oznaczenia DUPE/NEW MULT, przekreślenie nieważnych QSO i kursywę zaliczonych spotów. Zaznaczenie ma własne kolory, także bez fokusu. Dla zmienionych par zwykłego tekstu program ostrzega o kontraście poniżej 4,5:1 z uwzględnieniem alfa; ostrzeżenie nie blokuje zastosowania ani zapisu.
- Wybór języka English/Polski zapamiętywany w ustawieniach; napisy objęte katalogiem są aktualizowane od razu, bez restartu i odtwarzania okna. Nieprzetłumaczone teksty pozostają po angielsku.
- **Pomoc → Podręcznik użytkownika** otwiera osadzoną instrukcję, niezależnie od kolejności siedmiu dokumentów na liście. Plan wyglądu, lista funkcji i TODO są dostępne offline, a odnośniki między nimi działają bez drzewa źródeł. Własne teksty modułu wyglądu mają kompletne polskie tłumaczenia; ręczny odbiór natywnych dialogów pozostaje osobną weryfikacją.

## Synchronizacja sieciowa i status stacji

- Domyślna praca lokalna; **Opcje → Praca w sieci...** pozwala wybrać rolę serwer/klient i nazwę stacji. Serwer GUI udostępnia tylko aktualnie otwarty log, używając jego bazy SQLite, bez osobnego logu centralnego. Zmiana otwartego logu zatrzymuje pracę sieciową. Oddzielny serwer headless `contest_logger_server` pozostaje narzędziem legacy.
- Bieżące połączenie GUI Client/Host i serwera CLI używa trusted TCP bez TLS i uwierzytelniania klientów. Wszystkie osiągalne stacje mają odczyt i zapis; bezpieczeństwo zależy wyłącznie od zaufanej sieci LAN/VPN i firewall. Nie wystawiać serwera do Internetu.
- Kod zachowuje wewnętrzną ścieżkę TLS/tokenów, magazyn sekretów i role `read`/`write`/`admin`, ale nie są one dostępne w bieżącej konfiguracji GUI ani CLI i nie opisują aktualnego trybu wdrożeniowego.
- Trwały outbox, idempotentny replay, synchronizacja przyrostowa, snapshot, retencja zdarzeń i powiadomienia push z pollingiem awaryjnym.
- Klient musi mieć otwarty log z identyczną definicją YAML (SHA-256); lokalny UUID jest automatycznie wiązany z UUID logu serwera, bez tworzenia nowego logu. Istniejące lokalne QSO pozostają zachowane i trafiają do kolejki wysyłkowej.
- Serwer odrzuca drugą stację o tej samej nazwie (także nazwie serwera), bez rozróżniania wielkości liter i skrajnych spacji; zachowana jest również kontrola powtórzonego UUID.
- Porównywanie konfliktów QSO: przyjęcie serwera, ponowienie lokalnej zmiany lub ręczne scalanie pól z trwałym audytem. Role serwerowe oraz klient tylko do odczytu dotyczą wyłącznie zachowanej ścieżki legacy TLS/token, nie bieżącego trusted TCP.
- Centralne rezerwacje numerów seryjnych, lokalny cache i trwała kolejka żądań; nowe numery wymagają serwera, a potwierdzona rezerwacja pozostaje używalna offline. Operacje administracyjne z wariantu TLS/token nie są dostępne w bieżącym trusted TCP.
- Koordynacja CW: serwer atomowo przydziela zgłoszone pasmo jednej sesji, a odmowa wskazuje blokującą stację. Zgoda jest odnawiana podczas pracy kolejki; brak potwierdzenia nie pozwala rozpocząć kolejnego komunikatu. Po utracie łączności bieżący komunikat może się dokończyć, oczekujące są anulowane, a blokada wygasa. Po restarcie serwera nowe zgody są wstrzymane przez 10 sekund. Mechanizm nie steruje ręcznym PTT ani innymi programami i nie zastępuje sprzętowego interlocka; wymaga aktualnych wersji na wszystkich stacjach.
- **Options → Network status and queue...** pokazuje stan połączenia, rewizje, ostatni kontakt, outbox, konflikty i rezerwacje oraz listę aktywnie podłączonych stacji wybranego logu.
- Lista stacji prezentuje nazwę komputera, znak stacji, operatora i stan, z wyróżnieniem własnej stacji. Odświeżanie co 5 sekund i ręcznie; zmiana operatora bez ponownego łączenia. UUID pozostają identyfikatorami protokołu, a nie kolumnami tabeli. Brak opisów u starszych klientów/serwerów jest oznaczany jako **Not provided**.
- Metryki diagnostyczne serwera (endpoint wymagający roli administratora w wariancie legacy TLS/token), stan klientów, lag, liczniki outboxa i czasy transakcji; eksport diagnostyczny może dołączyć metryki, jeśli są dostępne.
- Backup przed migracją centralnej bazy i serwerowe `--restore-backup`; [procedura operacyjna](docs/Praca_sieciowa.md) opisuje instalację, ograniczenia trusted TCP/firewall, backup/restore, aktualizacje i utratę hosta.

Synchronizacja nie jest jeszcze potwierdzona do pracy w zawodach. Pozostają
pełne scenariusze awaryjne, próba odtworzenia w środowisku docelowym i pilotaż
wielostacyjny; szczegóły w [Siec.md](Siec.md) i [TODO.md](TODO.md).

## Zakres potwierdzony testami

- Testy Qt obejmują logowanie i edycję QSO przez UI, walidację, duplikaty i odświeżanie tabeli.
- CAT można testować bez radia przez Mock, Hamlib Dummy i lokalny `rigctld`; DX Cluster ma testy z lokalnym symulatorem Telnet.
- Testy synchronizacji obejmują trzy niezależne bazy klientów, konflikty, restart/retry, rezerwacje oraz centralny backup/restore. Testy UI i protokołu sprawdzają listę stacji, opisy komputera/operatora, zmianę operatora, rozłączenie, klienta tylko do odczytu i starszego klienta bez opisów. Testy koordynacji CW obejmują współzawodnictwo o pasmo, odmowę z nazwą stacji, wygaśnięcie po rozłączeniu, restart serwera i anulowanie kolejki po utracie zgody.
- CI buduje i testuje projekt na Linuxie i Windowsie. Testy programowe nie zastępują prób na fizycznym radiu, portach szeregowych ani kontrolerach audio/PTT.
