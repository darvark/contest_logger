# Plan: sterowanie radiem w Contest Loggerze, modem RTTY w GTTY

## Status i sposób prowadzenia

- Data przygotowania: 2027-01-01.
- Status: **plan; implementacja i testy jeszcze nie rozpoczęte**.
- [ ] I. Kontrakt, granice i protokół.
- [ ] II. Sterowanie radiem i PTT w loggerze.
- [ ] III. Tryb zewnętrznego kontrolera i interfejs TX w GTTY.
- [ ] IV. Koordynacja transmisji w loggerze.
- [ ] V. Synchronizacja stanu radia i interfejs użytkownika.
- [ ] VI. Testy integracyjne, regresje i dokumentacja.
- [ ] VII. Odbiór na sprzęcie i decyzja o udostępnieniu funkcji.

Zaznaczać zadania dopiero po ich wykonaniu i sprawdzeniu. Pod odpowiednim
etapem dopisywać datę, wersje obu projektów, polecenia, wyniki, pominięte
testy oraz ograniczenia; nie oznaczać całego etapu jako ukończonego, jeśli
pozostały blokujące zadania. Zmiany w repozytoriach wdrażać małymi partiami.

Stan bazowy w chwili analizy: Contest Logger `88e293e`, GTTY `06a7685`.
W obu katalogach istnieją niezacommitowane zmiany użytkownika, w GTTY również
w plikach istotnych dla planu. Przed implementacją ponownie sprawdzić stan
obu drzew, uwzględnić te zmiany i nie nadpisywać ich. Analiza dotyczyła
bieżących plików roboczych, nie wyłącznie powyższych commitów.

## Cel, założenia i zakres pierwszej wersji

```text
Contest Logger ─────────────── CAT: częstotliwość, tryb, PTT ──> radio
      │                                                           │
      └──── XML-RPC: sesja, przygotowanie/start/stan/abort ──> GTTY
                                                               │
radio ───────────── audio RX ──────────────────────────────────>│
radio <──────────── audio AFSK lub sygnał FSK ──────────────────┘
```

- Logger jako jedyny program steruje radiem, w tym PTT; GTTY generuje
  sygnał RTTY i dekoduje odbiór. Funkcje widoku i dekodera GTTY pozostają.
- Pierwsza wersja: lokalne SO1R, radio A, jeden VFO/tor TX, istniejące
  ograniczenia logu sieciowego, numerów rezerwowanych i OTRSP. Nie usuwać
  ograniczeń bez osobnego projektu koordynacji.
- Obsługiwane w pierwszej wersji: AFSK oraz FSK przez UART/DTR/RTS;
  PTT przez CAT. Oddzielny port PTT DTR/RTS w loggerze, TinyFSK, CAT text,
  VOX, Tune, CW ID, transmisja wpisywana ręcznie w GTTY, SO2R/SO2V i
  QSY z GTTY są poza pierwszą wersją. Przyczyny i przyszłe rozszerzenia
  należy opisać w dokumentacji. W szczególności TinyFSK hardware PTT
  nie może pracować w trybie wyłącznego PTT loggera.
- Dotychczasowy samodzielny tryb GTTY i obecny tryb integracji pozostają
  dostępne. Nowy tryb jest jawnie wybierany; brak możliwości protokołu,
  niezgodność konfiguracji lub błąd nie powodują cichego powrotu do starego.
- Pierwsze uruchomienie nowego trybu ma być bezpiecznie wyłączone domyślnie.
  Aktywacja wymaga konfiguracji oraz czytelnych ostrzeżeń operatora.
- GTTY zachowuje odbiór i dotychczasowe zdarzenia dwuklików. Za makra,
  zapis QSO i numerację odpowiada logger.

### Obecne punkty integracji

- Logger: [interfejs radia](../include/logger/radio/radio_service.h),
  [backend radiowy](../src/radio/radio_service.cpp),
  [klient XML-RPC](../src/network/gtty_client.cpp),
  [obsługa GTTY i CAT w oknie](../src/ui/main_window.cpp),
  [testy radia](../tests/test_radio_service.cpp),
  [symulator GTTY i testy UI](../tests/test_main_window_ui.cpp).
- GTTY: [RPC](../../GTTY/src/core/net/fldigi_rpc.cpp),
  [powiązanie RPC z oknem](../../GTTY/src/gui/main_window_rpc.cpp),
  [nadajnik](../../GTTY/src/core/transmitter.cpp),
  [otwieranie radia i PTT](../../GTTY/src/gui/main_window.cpp),
  [TX i makra](../../GTTY/src/gui/main_window_tx.cpp),
  [wodospad i strojenie](../../GTTY/src/gui/main_window_ui.cpp).
- Obecne `gtty.transmit_text` startuje TX; odpowiedź nie potwierdza nadania.
  `main.get_trx_state` nie potwierdza fizycznego stanu PTT. Obecny klient
  loggera obsługuje jedno żądanie naraz i timeout 3 s, a GTTY kieruje
  wywołania RPC do pętli GTK. Tego nie należy traktować jako gwarancji
  natychmiastowego abortu ani skutecznego PTT OFF.

## I. Kontrakt i bezpieczeństwo

### Niezmienniki

- [ ] W nowym trybie żaden kod GTTY nie otwiera CAT ani osobnego portu PTT,
  nie wysyła PTT ani nie zmienia trybu radia; wymaganie obejmuje również
  ścieżki otwierania portów, ustawienia profilu i powrotu po błędach.
  Port FSK pozostaje własnością GTTY i nie może kolidować z CAT/PTT.
- [ ] GTTY nie generuje preambuły, diddle, audio ani sygnału FSK przed
  jawnym `start`, wysłanym po udanym PTT ON i czasie przełączenia radia.
  Sprawdzić również inicjalizację linii FSK i zachowanie przy otwieraniu portu.
- [ ] Logger nie uznaje odpowiedzi PTT ON za fizyczny pomiar TX.
  Rozróżnić: polecenie przyjęte przez backend, odczyt potwierdzony przez
  radio, stan nieznany oraz błąd. Brak możliwości odczytu nie może być
  przedstawiany jako potwierdzenie fizyczne.
- [ ] Normalne PTT OFF następuje dopiero po zgłoszeniu przez GTTY końca
  ostatniego bitu i opróżnienia wyjścia. Abort ma pierwszeństwo i może
  uciąć znak; oznacza nadanie niepełne.
- [ ] W razie błędu, timeoutu, utraty sesji, zmiany kontekstu lub zamykania
  podjąć niezależne, możliwie szybkie próby zatrzymania modulacji i PTT OFF.
  Błąd PTT OFF lub brak odpowiedzi oznacza `UNKNOWN`, alarm i blokadę
  następnego TX do jawnego sprawdzenia i ponownej synchronizacji.
- [ ] Własne watchdogi oraz maksymalny czas TX są zabezpieczeniami
  programowymi, nie sprzętowym interlockiem. Awaria loggera, systemu,
  radia czy łącza CAT może pozostawić PTT aktywne. Wymagać niezależnego
  timeoutu radia/interlocku oraz możliwości ręcznego przerwania.
- [ ] Próby ponowienia i spóźnione odpowiedzi nie mogą wznowić anulowanego
  TX. Po timeoutcie PTT ON kolejna operacja OFF musi zostać wykonana
  **po** ewentualnie jeszcze wykonywanym ON; nie wolno uznać samego
  anulowania lokalnego callbacku za anulowanie komendy wysłanej do radia.

### Proponowany protokół `logger_tx_v1`

Wprowadzić oddzielną przestrzeń metod GTTY, np. `gtty.logger_tx.*`.
Poniższy kontrakt jest projektem do ustalenia w pierwszej partii zmian;
obie implementacje i testy muszą używać jednej opublikowanej specyfikacji.
Nie zmieniać znaczenia istniejących metod fldigi.

- [ ] Wykrywanie możliwości: wersja protokołu, instancja GTTY, wspierane
  metody TX, ograniczenia i status trybu zewnętrznego. Brak zgodności
  blokuje nowy TX; odbiór/dwukliki nie muszą od tego zależeć.
- [ ] Wyłączne `acquire` tworzy sesję z identyfikatorem i ograniczoną
  czasowo dzierżawą. Drugi klient dostaje błąd zajętości. Identyfikatory
  sesji i transmisji nie są mechanizmem uwierzytelnienia.
- [ ] `prepare(session, tx_id, text)` waliduje RTTY, długość/znaki,
  metodę, gotowość audio/keyera oraz pusty bufor; rezerwuje transmisję
  **bez startu wyjścia**. Odpowiedź zawiera identyfikatory i stan.
- [ ] `start(session, tx_id)` uruchamia dokładnie wcześniej przygotowany TX.
  Ponowienie tego samego identyfikatora nie rozpoczyna drugiej transmisji.
  `status` zwraca m.in. `prepared`, `sending`, `draining`, `done`,
  `aborted` lub `error` oraz przyczynę i identyfikator instancji.
- [ ] `abort(session, tx_id)` jest idempotentne także po zakończeniu.
  `release` zwalnia sesję tylko po zatrzymaniu TX. Restart GTTY zmienia
  identyfikator instancji; stan sprzed restartu nie jest odtwarzany jako TX.
- [ ] Żądania mutujące są identyfikowane i porządkowane w sesji. Opóźnione
  `prepare/start` po abort, wygaśnięciu sesji lub restarcie są odrzucane.
  Powtórzenie z tym samym ID i inną treścią jest błędem. Zachować wyniki
  terminalne wystarczająco długo, aby bezpiecznie rozstrzygać powtórzenia;
  po ich utracie nie startować automatycznie.
- [ ] Odnowienie dzierżawy i `status` nie przedłużają automatycznie
  przygotowanego TX w nieskończoność. Oddzielić limit przygotowania,
  watchdog łączności i bezwzględny maksymalny czas transmisji. Zegary
  monotoniczne i limity obowiązują lokalnie; nie porównywać zegarów hostów.
- [ ] Ustalić i udokumentować typy, limity, kody błędów, wersjonowanie,
  semantykę każdej odpowiedzi i zachowanie przy błędnych danych. Jeśli
  użyte będą struktury XML-RPC, rozbudować obecny parser loggera i testy;
  jeśli pojedynczy string z JSON, walidować jego schemat, typy i rozmiar.
  Nie polegać na obecnym spłaszczaniu pierwszego `<value>` do tekstu.
- [ ] Określić granice czasu na podstawie pomiarów: interwał odnowienia,
  timeout pojedynczego żądania, watchdog, czas PTT lead, czas opróżniania
  wyjścia oraz maksymalny TX. Interwał odnowienia musi dawać zapas na
  opóźnienia; obecne sekwencyjne odpytywanie co sekundę nie stanowi
  gwarancji czasu reakcji.
- [ ] XML-RPC GTTY nie uwierzytelnia klientów. Domyślnie używać localhost,
  przy pracy zdalnej jedynie izolowanej zaufanej sieci; nie wystawiać
  portu do Internetu. Sesja nie chroni przed innym klientem sieciowym.

**Odbiór I:** spisany, wspólny kontrakt i testowe scenariusze stanów,
zatwierdzone limity i jawna lista możliwości; brak zmian obecnego zachowania.

## II. Contest Logger: radio i PTT

Zależność: I. Testy dodawać razem z każdą zmianą backendu.

- [ ] Rozszerzyć `RadioWorker::Backend`, `RadioWorker` i `RadioController`
  o ustawianie trybu i PTT z identyfikatorem żądania oraz osobnym wynikiem
  sukcesu/błędu. Zachować pojedynczego właściciela uchwytu Hamlib i
  wykonywanie operacji w istniejącym wątku radia.
- [ ] Zaimplementować `rig_set_mode` i `rig_set_ptt` z prawidłowym VFO,
  weryfikacją obsługi, zachowaniem szerokości filtra tam, gdzie możliwe,
  oraz czytelnymi błędami. Odczyt PTT stosować tylko, gdy obsługiwany;
  brak odczytu jawnie reprezentować. Ustalić konfigurację metody PTT Hamlib
  dla bezpośredniego CAT i `rigctld`; nie zakładać, że to samo działa
  dla każdego backendu i modelu.
- [ ] Zaprojektować priorytet PTT OFF względem odpytywania CAT i kolejkowanych
  operacji. Ograniczyć timeouty oraz ponowienia; podczas TX nie dopuścić,
  by polling i zbędne strojenia głodziły OFF. Jeżeli wywołanie Hamlib
  już blokuje wątek, odnotować rzeczywiste ograniczenie czasu reakcji;
  nie tworzyć równoległego niezsynchronizowanego dostępu do uchwytu.
- [ ] Przy timeoutcie ON, rozłączeniu i zamykaniu uporządkować kolejkę tak,
  aby spóźniony ON nie wystąpił po ostatnim OFF. Zakończenie operacji,
  zamknięcie uchwytu i ponowne połączenie nie mogą samoczynnie odblokować
  TX w stanie nieznanym.
- [ ] Rozszerzyć Mock o tryb, PTT, kontrolowane błędy/opóźnienia i zapis
  kolejności; dodać testy VFO, trybu, ON/OFF, niedostępnego radia,
  nieobsługiwanej operacji, timeoutu, opóźnionej odpowiedzi i rozłączenia.
  Sprawdzić też budowanie bez Hamlib.
- [ ] Sprawdzić współistnienie z CW, istniejącymi kontrolerami i portami:
  w pierwszym etapie nie dopuścić do równoległego nadawania CW/RTTY ani
  do otwierania tego samego fizycznego portu przez niezależny keyer.

**Odbiór II:** testy Mock przechodzą; Hamlib Dummy/rigctld sprawdzone
tam, gdzie wspierają daną operację; PTT OFF i błędy są widoczne w UI.

## III. GTTY: kontroler zewnętrzny i modem

Zależność: I; etap może przebiegać równolegle z II.

- [ ] Dodać trwały, jawny tryb zewnętrznego kontrolera; przełączać tylko
  w stanie bezczynności. W tym trybie odłączyć wszystkie drogi CAT i PTT,
  włącznie z niezależnym `openPttPort`, przełączaniem trybu, Tune, CW ID,
  TinyFSK PTT i CAT text. Nie zmieniać zachowania trybu samodzielnego.
- [ ] Przy aktywnej sesji zablokować lub jawnie odrzucić TX z GUI, makr,
  Auto CQ, starszych metod RPC i innych klientów. Sprawdzić również
  zmianę profilu, preferencji, modemu, urządzenia i zamknięcie okna.
  W razie konfliktu pokazać przyczynę operatorowi.
- [ ] Rozdzielić przygotowanie danych/urządzenia od startu nadajnika.
  Żadne `startTx`, preambuła, keyer ani źródło audio nie mogą ruszyć
  podczas `prepare`; błędy inicjalizacji muszą dotrzeć do loggera.
- [ ] Dodać maszynę stanów, dzierżawę, identyfikatory i semantykę RPC
  z etapu I. Przy wygaśnięciu dzierżawy lub zamknięciu zatrzymać wyjście
  i unieważnić sesję; ponowne połączenie nie wznawia transmisji.
- [ ] Watchdog nie może polegać wyłącznie na działaniu pętli GTK.
  Zaprojektować bezpieczne dla wątków zatrzymanie toru audio/FSK przy
  zablokowanym GUI, bez blokowania callbacku audio. Zweryfikować granice:
  awaria procesu/systemu i sprzętu wymaga zabezpieczenia zewnętrznego.
- [ ] Rozdzielić koniec bufora od rzeczywistego opróżnienia wyjścia.
  AFSK: uwzględnić buforowanie backendu audio, ostatni bit i opóźnienie
  urządzenia; istniejące 120 ms jest heurystyką, nie dowodem dla każdego
  urządzenia. FSK UART/DTR/RTS: sprawdzić fizyczne zakończenie znaku i
  bufora sterownika/keyera. Jeśli nie da się wiarygodnie ustalić końca,
  nie zgłaszać gwarantowanego `done`; potrzebny ograniczony, opisany i
  zweryfikowany sprzętowo margines albo błąd/wyłączenie danej metody.
- [ ] Obsłużyć awarię urządzenia i brak callbacków audio: nie zgłaszać
  sukcesu i nie czekać bez końca. `abort` zatrzymuje bieżący sygnał
  oraz usuwa niezrealizowany tekst.
- [ ] Rozszerzyć `test_fldigi_rpc`, `test_transmitter`, testy FSK i testy
  ustawień o nowe stany, powtórzenia, wygaśnięcie, błędy oraz brak
  regresji samodzielnego GTTY i dotychczasowych klientów fldigi.

**Odbiór III:** testowo da się przygotować tekst bez sygnału, uruchomić
go raz i rozróżnić faktyczne zakończenie, abort i błąd; żaden test trybu
zewnętrznego nie wykonuje CAT/PTT w GTTY.

## IV. Contest Logger: koordynator TX

Zależności: I, II i III.

- [ ] Wydzielić koordynację z `MainWindow` do testowalnej maszyny stanów
  korzystającej z `RadioController` i klienta GTTY; UI przekazuje zamiar
  i prezentuje status. Nie używać `m_gttySending` jako odpowiednika
  faktycznego stanu radia lub transmisji.
- [ ] Normalna sekwencja: walidacja kontekstu i aktualnych danych radia →
  uzyskanie sesji → `prepare` → ustawienie/ewentualna weryfikacja trybu →
  PTT ON → odczekanie lead od właściwego potwierdzenia → `start` →
  obserwacja `sending/draining/done` i odnowienia sesji → PTT OFF →
  ewentualne przywrócenie trybu → zwolnienie sesji. Po każdym kroku
  weryfikować aktualność operacji i kontekstu.
- [ ] Jednoznacznie ustalić politykę przywracania trybu: zapamiętać tryb
  tylko z wiarygodnego odczytu; nie nadpisywać bez ostrzeżenia późniejszej
  zmiany operatora. Błąd przywracania wyświetlić osobno od błędu PTT.
- [ ] `Esc`, utrata radia/GTTY, zmiana kontekstu, zamykanie i timeout:
  unieważnić generację operacji, przerwać GTTY oraz zażądać OFF niezależnie
  od wyniku RPC. Nie czekać na trzysekundowy timeout zwykłego pollingu
  przed rozpoczęciem lokalnej ścieżki PTT OFF.
- [ ] Zaprojektować kolejkowanie/przerywanie żądań w `GttyClient`:
  heartbeat, status, kliknięcia i aktualizacja radia nie mogą zagłodzić
  abortu. Uwzględnić, że serwer i GTK mogą być zajęte; osobne żądanie
  nie daje samo w sobie gwarancji wyprzedzenia. PTT OFF pozostaje lokalne.
- [ ] Utrzymywać blokadę TX w stanie nieznanym, również po reconnect.
  Jawna procedura operatora potwierdza sprawdzenie radia, próbuje OFF i
  ponownie synchronizuje oba programy; nie sugerować, że kliknięcie
  potwierdza fizyczny stan PTT.
- [ ] Testować deterministycznie kolejność, warunki wyścigu, opóźniony ON,
  timeouty każdego kroku, zmianę kontekstu, podwójny F-key, abort w każdej
  fazie, restart GTTY/loggera i brak potwierdzenia OFF.

**Odbiór IV:** żaden scenariusz testowy nie uruchamia modulacji przed
PTT ON i lead; OFF nie poprzedza `done` przy normalnym zakończeniu;
niepewność oraz błędy nie wyglądają jak sukces.

## V. Stan radia, UX i konfiguracja

Zależności: I–IV.

- [ ] Przekazywać do GTTY stan radia z loggera: co najmniej częstotliwość
  VFO, rzeczywisty tryb/wstęgę, ważność i identyfikator instancji/sesji.
  Rozdzielić stan zewnętrzny od `rigState_.connected`, który obecnie
  zakłada lokalne CAT. Przetestować RTTY/RTTYR i LSB/USB/DATA, odwrócenie
  tonów, AFC oraz przeliczenia częstotliwości mark.
- [ ] Po utracie aktualnego stanu jawnie oznaczyć go jako nieaktualny,
  wyłączyć zależne wyliczenia lub je oznaczyć; nie zastępować go po cichu
  ręczną częstotliwością. Przed TX sprawdzić aktualność i zgodność trybu.
- [ ] W pierwszej wersji wyłączyć w GTTY sterowanie radiem: przyciski pasm,
  QSY z wodospadu/skimmera/bandmapy, zmianę filtra i IF shift oraz
  mutujące metody `rig.*` i `main.set_frequency`. Nie udawać, że lokalne
  przestawienie wskazania rzeczywiście nastroiło radio. Sterowanie z GTTY
  przez żądania do loggera jest osobnym rozszerzeniem.
- [ ] Rozdzielić tryb contestu `RTTY` od CAT `LSB/USB/DATA/RTTY/RTTYR`.
  Zmiana trybu fizycznego dla AFSK nie może bezwiednie zamieniać emisji
  logu na SSB. Wyświetlać oba znaczenia i wykrywać niezgodne ustawienia.
- [ ] Dodać ustawienia nowego trybu, metody PTT, trybu radia dla AFSK/FSK
  oraz czasów; walidować konflikty portów i możliwości radia/modemu.
  Nie domyślać się uniwersalnego trybu odpowiedniego dla każdego TRX.
- [ ] W obu UI pokazywać właściciela sterowania, sesję, gotowość,
  żądany/znany stan PTT i `UNKNOWN`, etap TX oraz czytelne błędy.
  Dodać tłumaczenia zgodnie z konwencjami projektów.

**Odbiór V:** operator widzi faktyczny podział odpowiedzialności; radio
nie jest strojone ani kluczowane przez GTTY; AFSK nie zmienia QSO na SSB.

## VI. Testy, migracja i dokumentacja

Zależności: IV i V.

- [ ] Test kontraktu uruchamia rzeczywisty serwer RPC GTTY i klienta
  loggera, nie tylko dwa osobne fake'i. Bez podłączonego RF symulować
  radio, audio/FSK i awarie. Sprawdzić serializację, pełną sekwencję,
  jednoczesnych klientów, restart, opóźnienia i wygasanie sesji.
- [ ] Testy regresji starego trybu: dotychczasowe `gtty.transmit_text`,
  dwukliki, działanie GTTY bez loggera i pozostali klienci fldigi.
  Nowy logger ze starym GTTY i odwrotnie: czytelna niezgodność przy
  wyborze nowego trybu, bez automatycznego przełączenia trybu.
- [ ] Testy negatywne: błędne/za duże dane, utrata audio, brak FSK,
  nieobsługiwane CAT PTT/tryb, błędna wstęga, utrata CAT, konflikt
  z CW, niezaufany lub drugi klient, odłączenie w każdej fazie,
  wstrzymanie pętli GTK, spóźnione polecenia, utrata odpowiedzi `done`.
- [ ] Ustalić docelowe mierzalne limity z etapu I i zapisać wyniki testów:
  czas reakcji na abort przy sprawnym systemie, czas wykrycia zerwania,
  czas od ostatniego bitu do OFF oraz maksymalne opóźnienie synchronizacji
  stanu. Podać urządzenie i warunki; nie traktować wyników jako gwarancji
  przy zablokowanym sterowniku lub awarii systemu.
- [ ] Uruchomić ukierunkowane testy, następnie odpowiednie pełne zestawy.
  Przykładowo po skonfigurowaniu buildów:

  ```sh
  cmake --build build/debug --target radio_tests ui_tests
  ctest --test-dir build/debug --output-on-failure -R '^(radio_tests|ui_tests)$'
  cmake --build ../GTTY/build --target test_fldigi_rpc test_transmitter test_fsk_keyer
  ctest --test-dir ../GTTY/build --output-on-failure -R '^(test_fldigi_rpc|test_transmitter|test_fsk_keyer)$'
  ```

  Dostosować katalogi i cele do rzeczywistej konfiguracji; testy z pominiętym
  wyświetlaczem, Hamlib lub sprzętem oznaczyć jako pominięte, nie zaliczone.
- [ ] Zaktualizować instrukcję GTTY w loggerze, dokumentację integracji,
  radia i nadawania GTTY oraz opis protokołu, wersji i migracji. Opisać
  stare/nowe tryby, konfigurację CAT i urządzeń, AFSK vs FSK, ograniczenia,
  stan nieznany, wymagany interlock, procedurę abortu i wycofania zmian.

**Odbiór VI:** wyniki automatyczne i pominięcia zapisane; oba programy
budują się; migracja i zachowanie starszych wersji są jednoznaczne.

## VII. Odbiór sprzętowy i wydanie

Zależność: VI. Nie uznawać testów symulatora za potwierdzenie działania RF.

- [ ] Najpierw test bez toru RF i sprawdzenie polaryzacji linii/portów.
- [ ] Na sztucznym obciążeniu i małej mocy sprawdzić osobno AFSK i każdą
  deklarowaną metodę FSK, zgodny tryb radia, wstęgę, poziomy oraz poprawne
  dekodowanie początku i końca wiadomości.
- [ ] Zmierzyć rzeczywistą kolejność i marginesy PTT/sygnału na interfejsie,
  w tym po kolejkowaniu audio, długich tekstach, abort i timeout.
- [ ] Sprawdzić utratę CAT/GTTY, zamknięcie procesów i działanie niezależnego
  timeoutu radia/interlocku. Testować tylko w sposób bezpieczny dla sprzętu.
- [ ] Zapisać model TRX, system, wersje Hamlib/programów, urządzenia,
  konfigurację, pomiary, wynik i ograniczenia. Niesprawdzone kombinacje
  oznaczyć jako nieweryfikowane.
- [ ] Udostępnić tryb jako opt-in dopiero po pozytywnym odbiorze;
  pozostawić możliwość powrotu do obecnego trybu po zatrzymaniu TX i
  sprawdzeniu PTT. Nie usuwać istniejącej integracji w tym samym kroku.

**Odbiór VII:** udokumentowane wyniki sprzętowe i jawna decyzja o wydaniu.
