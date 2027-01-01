# Plan natywnego RTTY w Contest Loggerze

## Status

Plan przygotowany 2027-01-01. Pierwszy silnik: kod GTTY, zgodnie z wyborem
użytkownika. Zadania odznaczać dopiero po implementacji i weryfikacji.
Wpisywać wyniki testów, pominięcia i użyty sprzęt; sam build nie jest
potwierdzeniem działania radia.

- [ ] I. Wydzielenie i weryfikacja kodu modemu GTTY.
- [ ] II. Natywny odbiór i wybór urządzenia audio.
- [ ] III. Okna XY i tekstu, wybór i konfiguracja dekoderów.
- [ ] IV. Natywne nadawanie AFSK i sekwencjonowanie PTT.
- [ ] V. Sprzętowe FSK i dalsze silniki dekodujące.
- [ ] VI. Testy integracyjne, pakowanie, dokumentacja i odbiór.

Ten plan zastępuje dla funkcjonalności natywnej
[plan zewnętrznej integracji](Plan_logger_GTTY_sterowanie_radiem.md).
Dotychczasowej integracji XML-RPC nie usuwać ani nie zmieniać bez potrzeby:
pozostaje osobnym, jednoznacznie wybieranym sposobem pracy.

## Cel i zachowanie użytkownika

- Wybranie emisji RTTY otwiera co najmniej dwa oddzielne panele/okna:
  rzeczywisty XY-scope oraz tekst RX/TX. Dla każdego aktywnego dekodera
  powstaje osobny panel tekstowy. Możliwość ponownego otwarcia zamkniętego
  panelu i zachowanie układu są częścią gotowej funkcjonalności.
- Konfiguracja umożliwia wybór dostępnych silników. Każdy aktywny silnik
  otrzymuje niezależny strumień i panel.
- Przenieść niezbędną konfigurację: urządzenia i kanały RX/TX, poziom TX,
  prędkość, mark/shift/reverse, wariant Baudot, USOS, AFC/ATC, squelch,
  metodę PTT i czasy. Pokazywać brak dostępności sprzętu i błędy.
- Logger pozostaje jedynym właścicielem radia i PTT. Na początek praca
  lokalna SO1R na radiu A; rozszerzenie na inne układy wymaga osobnego
  projektu arbitrażu.
- Wprowadzanie kolejnych etapów nie może przedstawiać niezaimplementowanego
  TX jako działającego ani niepostrzeżenie przekierować makr z GTTY.

## I. Rdzeń modemu i prawa

- [x] Ustalić przypięty commit źródła GTTY i zanotować ewentualne różnice
  lokalnego drzewa. Przenieść wyłącznie potrzebne pliki GTTY wraz z ich
  nagłówkami licencyjnymi i informacją o pochodzeniu; nie kopiować
  niezwiązanych modułów logowania, CAT, innych emisji ani GUI GTK.
- [ ] Osobny cel biblioteki DSP: Baudot, matched-filter RX i XY scope,
  następnie modulator AFSK i w razie potrzeby FSK keyer. Unikać
  jednoczesnego kopiowania innego niezależnego właściciela radia GTTY.
- [ ] Sprawdzić wymagania GPL-3.0-or-later i wszystkich zależności,
  zachować autorstwo oraz dołączyć wymagane informacje w dystrybucji.
- [ ] Ustalić API niezależne od Qt dla próbek, parametrów i wyników,
  z obudową Qt do komunikacji z GUI. Walidować częstotliwości,
  częstotliwość próbkowania, prędkość i rozmiary buforów.
- [ ] Testy znanych wektorów Baudot oraz syntetycznych próbek RX/XY:
  różne szybkości, odwrotna polaryzacja, granice bloków, reset i AFC.

Odbiór: odtwarzalne źródło, przypisana licencja, testowany rdzeń bez radia.

### Postęp: 2027-01-01

- Przeniesiono niezmienione pliki Baudot i dekodera matched-filter z GTTY
  `06a7685ba97f129b9dbbc97a2758869f2124a604`; modulator i ring buffer
  służą odpowiednio do generowania sygnałów testowych i buforowania RX.
  Źródło i autorstwo
  opisano w `third_party/gtty/README.md`, instalowanym wraz z pakietem.
- Dodano bibliotekę `logger_rtty` i interfejs dekodowania bloków próbek,
  zwracający tekst i punkty XY; wejście i konfiguracja są walidowane.
  W tym kroku interfejs nie był jeszcze podłączony do GUI ani urządzeń audio.
- `cmake --build build --target contest_logger rtty_tests ui_tests -j 4`:
  sukces. `ctest --test-dir build --output-on-failure -R '^rtty_tests$'`:
  sukces; syntetyczny sygnał obejmuje 45,45/75 baud, reverse, 12/48 kHz,
  nieciągłe granice bloków, reset i walidację błędnego wejścia.
- `QT_QPA_PLATFORM=offscreen ./build/ui_tests gttyClicksAndRunsMacros
  gttyClickMultipleExchangeFields gttyConditionalExchange`: 7 wyników
  pozytywnych, brak błędów. Rzeczywiste audio, radio, AFC, UI natywnego
  RTTY oraz Windows nie były testowane.
- W tym kroku nie zaimplementowano jeszcze dwóch okien, wyboru silnika
  i urządzenia, obsługi audio ani TX/PTT.

## II. Odbiór audio

- [ ] Wybrać i uzasadnić przenośny backend audio, sprawdzić Linux/Windows,
  urządzenia USB i ich identyfikatory oraz zachowanie przy braku urządzeń.
- [ ] Wątek audio nie może blokować GUI ani wykonywać kosztownych operacji
  DSP w callbacku. Ograniczony bufor i wątek odbiornika; jawne przepełnienia
  i bezpieczne zamykanie oraz ponowne otwieranie urządzenia.
- [ ] Obsłużyć sample rate i kanał wejściowy, konwersję do częstotliwości
  DSP, utratę/przywrócenie urządzenia, ciszę i błędy. Dopilnować, aby
  zmiana ustawień nie mieszała próbek ze starej i nowej konfiguracji.
- [ ] Utworzyć niezależne instancje każdego aktywnego dekodera; tekst i XY
  przekazywać do Qt w sposób ograniczający obciążenie i wzrost pamięci.
- [ ] Testować przez wstrzykiwanie próbek oraz symulację awarii; ręcznie
  potwierdzić realne wejście audio.

Odbiór: dekodowanie słyszanego RTTY z wybranego urządzenia lub czytelny błąd.

### Postęp: warstwa audio RX

- [x] Dodać opcjonalny backend i wstrzykiwane wejście do testów.
- [x] Przekazywać próbki do dekodera poza callbackiem oraz zgłaszać
  przerwy strumienia, błędy wejścia i zamykania.
- [x] Przetestować syntetyczny odbiór oraz kompilację bez PortAudio.
- [ ] Podłączyć odbiornik do GUI i zweryfikować działanie na sprzęcie.

- Dodano opcjonalne wejście PortAudio, enumerację urządzeń i wybór kanału.
  Indeks jawnie wskazanego urządzenia jest sprawdzany razem z jego nazwą i
  nazwą host API; nie jest trwałym identyfikatorem. W przypadku domyślnego
  kanału mieszane są pierwsze dwa kanały lub używane jest wejście mono.
- Callback przekazuje próbki przez ograniczony bufor SPSC; dekodowanie odbywa
  się w osobnym wątku. Przepełnienie lub utrata próbek zatrzymuje publikację
  do czasu odrzucenia kolejki; dekoder jest resetowany przed przetworzeniem
  kolejnych próbek. Zliczane są nieciągłości i
  znana liczba utraconych próbek; liczba próbek utraconych przez samo
  urządzenie może być nieznana. Bufor tekstu i liczba punktów XY są ograniczone,
  a przepełnienie tekstu zatrzymuje odbiór z błędem.
- `requestStop()` nie czeka; `stop()` i destruktor oczekują na zakończenie
  otwierania/odczytu i zamknięcie wejścia. Długi czas reakcji sterownika może
  więc opóźnić te operacje; integracja z GUI musi to uwzględnić.
- Na Linux zbudowano `contest_logger`, `rtty_tests` i `rtty_audio_tests`
  oraz uruchomiono oba zestawy testów z PortAudio i ponownie przy
  `-DLOGGER_ENABLE_RTTY_AUDIO=OFF`. Testy wykorzystują syntetyczny sygnał i
  atrapę wejścia; sprawdzają m.in. restart, błędy wejścia i zamykania,
  nieciągłości, przepełnienie bufora próbek oraz brak backendu.
- Regresja dotychczasowej integracji GTTY: trzy wybrane scenariusze UI,
  łącznie 7 wyników pozytywnych.
- W tym kroku nie przetestowano fizycznego wejścia, urządzeń USB ani Windows.
  Nie było jeszcze dialogu urządzeń, integracji z oknami ani TX/PTT.

### Postęp: ponawianie wejścia RX

- [x] Po przejściowym błędzie jawnie wybranego wejścia ponawiać otwarcie
  co około dwie sekundy, nie blokując GUI; po wznowieniu ostrzegać, że
  odebrany tekst może być niepełny. Opuszczenie RTTY anuluje kolejne próby.
- [x] Odróżniać błędy wejścia możliwe do ponowienia od błędów dekodera,
  konfiguracji i zamykania; nie ponawiać automatycznie po nieudanym zamknięciu
  ani dla domyślnego wejścia. Poprzedni wykres XY jest usuwany po błędzie.
- Testy wykorzystują atrapy: utratę wejścia, nieudane ponowne otwarcie,
  wznowienie dekodowania, błąd zamykania, wejście domyślne i wyłączenie RX.
  Atrapa API PortAudio sprawdza klasyfikację błędów otwarcia i sprzątania.
  Kompilacja aplikacji i pełne zestawy `rtty_audio_tests` oraz
  `rtty_ui_tests` przeszły na Linux z PortAudio i bez niego; oba zestawy
  przeszły także z ASan/UBSan w lokalnej konfiguracji.
  Lista urządzeń nadal musi pasować do zapisanego indeksu, nazwy i host API;
  zmiana kolejności może wymagać ponownego wyboru. Te dane nie są trwałym
  identyfikatorem fizycznym. Nie testowano hotplug ani Windows.

## III. Okna i konfiguracja

- [ ] Po wejściu w tryb RTTY utworzyć/pokazać okno XY i co najmniej jedno
  okno tekstu RX/TX. Po opuszczeniu trybu określić i przetestować zasady
  zamknięcia/zatrzymania urządzeń oraz zachowania tekstu.
- [ ] Wykres XY pokazuje próbki ze scope, nie sztuczną animację; ograniczyć
  liczbę punktów i częstotliwość odświeżania.
- [ ] Każdy aktywny dekoder ma osobny, nazwany panel tekstu RX i echo TX;
  dostępne kopiowanie i czyszczenie, czytelne rozróżnienie kierunków.
- [ ] Dodać dialog ustawień i zapis lokalny. Walidować urządzenia i
  parametry przed uruchomieniem; odrzucać niewspierany silnik zamiast
  cicho wybierać inny. Zmiany w trakcie TX muszą być zablokowane.
- [ ] Dodać odpowiednie akcje ponownego otwarcia, tłumaczenia, testy UI
  i dokumentację. Nie wysyłać automatycznie rozpoznanego tekstu do logu.

Odbiór: wybór RTTY pokazuje wymagane, funkcjonalne okna i status odbioru.

### Postęp: okna eksperymentalnego odbioru

- [x] Dodać dwa panele dla jednego silnika GTTY Matched: rzeczywisty XY
  i tekst RX, z jawnym statusem oraz komunikatem o braku natywnego TX.
- [x] Dodać wyłączoną domyślnie, zapisywaną opcję natywnego RX; po jej
  włączeniu wejście w RTTY panelu A pokazuje panele i uruchamia odbiór,
  a opuszczenie RTTY ukrywa panele i asynchronicznie zatrzymuje wejście.
- [x] Umożliwić ponowne otwarcie paneli z menu Window, czyszczenie tekstu
  i wyświetlanie błędów; tekst zostaje w pamięci po zmianie emisji.
- [x] Dodać dialog wyboru wejścia/kanału i parametrów dekodera oraz
  pole wyboru silnika z jedyną dostępną opcją GTTY Matched.
- [ ] Dodać kolejne silniki i osobne panele oraz konfigurację TX.
- Przetestowano syntetyczny sygnał od wejścia przez dekoder do tekstu i
  rzeczywistych punktów wykresu, szybkie zmiany trybu w trakcie zamykania,
  ponowne otwarcie paneli i zgłaszanie błędów. Testy RTTY przechodzą z
  PortAudio i bez niego; wybrane testy dotychczasowego GTTY także przechodzą.
  Sprzęt audio, Windows i rzeczywisty odbiór radiowy nie były testowane.
- Opcja natywnego RX nie zmienia dotychczasowego GTTY ani F1–F8: jeśli
  zewnętrzne GTTY jest skonfigurowane, nadal może nadawać. Zamykanie programu
  nadal może czekać na sterownik audio; w trakcie zmiany trybu GUI nie czeka.

### Postęp: zachowanie układu paneli

- Zachowywana jest osobna widoczność panelu XY i każdego panelu tekstowego
  przy wyjściu z RTTY, wyłączeniu dekodera i zamknięciu programu. Układ
  doków jest zapisywany przez istniejący mechanizm okna; przywrócenie
  domyślnego układu pokazuje aktywne panele. Testy obejmują zmianę emisji,
  ponowne uruchomienie, zamknięcie i ponowne otwarcie panelu oraz reset.
  Przeszły testy UI na Linux, także z ASan/UBSan bez opcjonalnych backendów.

### Postęp: konfiguracja odbioru

- [x] Dodać trwały wybór wejścia, kanału, sample rate, silnika oraz
  parametrów baud/mark/shift/reverse, AFC/ATC, squelch i USOS.
- [x] Walidować konfigurację, odrzucać nieznany silnik oraz pokazywać
  błędne lub nieaktualne ustawienia bez automatycznego wyboru innego wejścia.
- [x] Przy zmianie ustawień zatrzymać RX asynchronicznie i uruchomić nową
  konfigurację dopiero po zamknięciu poprzedniego strumienia.
- Listę urządzeń pobiera osobny wątek. Jawnie wybrane wejście jest sprawdzane
  według indeksu, nazwy i host API; identyczne nazwy w tym samym host API są
  niejednoznaczne i odrzucane. Indeks nie jest trwałym identyfikatorem:
  zmiana kolejności może wymagać ponownego wyboru.
- Testy obejmują zapis/odczyt, uszkodzone ustawienia, nieobsługiwany silnik,
  nieaktualne i niejednoznaczne urządzenia, walidację kanału, nieblokującą
  zmianę konfiguracji oraz dekodowanie syntetycznego sygnału 75 baud.
  Kompilacja i testy przechodzą z PortAudio i bez niego. Nie wykonano testów
  na fizycznym audio ani Windows; późniejsze ograniczone ponawianie wejścia
  opisano w sekcji „Postęp: ponawianie wejścia RX”.
- Opcje dotyczą wyłącznie RX. Natywne TX/PTT, blokowanie zmian konfiguracji
  przyszłego TX i echo nadawania pozostają niezrealizowane.

## IV. Nadawanie AFSK i radio

- [ ] Rozszerzyć istniejący `RadioController` o asynchroniczne CAT PTT i
  ustawianie trybu, osobne wyniki operacji i reprezentację stanu nieznanego.
  Żadne drugie połączenie do tego samego portu nie przejmuje radia.
- [ ] Wydzielić i przetestować modulator AFSK GTTY i jego obsługę audio.
  Obsłużyć Baudot, preambułę, diddle, końcowe bity, poziom i echo TX.
- [ ] Koordynator TX: sprawdzenie urządzeń i kontekstu → przygotowanie →
  wybór trybu radia → PTT ON → lead → sygnał → końcowe bity i opróżnienie
  wyjścia audio → PTT OFF → opcjonalne przywrócenie trybu. `Esc` natychmiast
  zatrzymuje modulację i uruchamia próbę PTT OFF.
- [ ] Nie utożsamiać końca bufora próbek z końcem dźwięku na wyjściu.
  Zmierzyć opóźnienie urządzeń, uwzględnić margines i nie przedstawiać
  szacowanego końca jako sprzętowego potwierdzenia.
- [ ] Blokować kolizje z CW, zewnętrznym GTTY, zmianą radia i konfiguracji;
  nie dopuścić do późnego PTT ON po abort. Utrata CAT/audio lub błąd OFF
  daje jawny stan nieznany i blokuje kolejne TX.
- [ ] PTT ON/OFF nie zastępuje sprzętowego interlocku ani timeoutu radia.
  Testować na sztucznym obciążeniu i małej mocy.

### Postęp: wyjście audio i CAT PTT — przed MVP

- [x] Dodać przygotowanie i asynchroniczne odtwarzanie skończonego AFSK
  przez wybrany kanał PortAudio, z walidacją urządzenia, osobnym startem,
  błędami zapisu/opróżniania i możliwością żądania zatrzymania. Do czasu
  jawnego startu otwarty strumień nie odtwarza próbek.
- [x] Dodać niskopoziomowe żądania CAT PTT ON/OFF w istniejącym kontrolerze,
  domyślnie wyłączone i wymagające jawnego włączenia przed otwarciem radia.
  Wyniki mają identyfikator i rozróżniają błąd oraz niepewny wynik.
- Testy wykorzystują atrapy PortAudio i wyjścia, Hamlib Dummy oraz utratę
  rigctld; bez PortAudio i Hamlib dostępne są jawne błędy. Wynik Hamlib
  może być sukcesem nawet po utracie rigctld (np. przez cache PTT); po
  wykrytym błędzie komunikacji próba OFF nadal jest wykonywana, ale jej
  wynik nie jest uznawany za pewny, a ON zostaje zablokowane w tej sesji.
- Kompilacja aplikacji i siedem zestawów testów radio/RTTY przeszły z
  Hamlib i PortAudio; pięć odpowiednich zestawów oraz kompilacja przeszły
  też bez obu bibliotek. Trzy scenariusze UI GTTY również przeszły.
  Testy wyjścia i nadajnika audio przeszły także z ASan/UBSan. Główny
  zestaw CI instaluje nagłówki PortAudio, aby kompilować tę ścieżkę.
- **Nie jest to MVP nadawania:** brak koordynatora TX i jego arbitrażu,
  podłączenia anulowania ON do abort, blokady przeżywającej restart procesu
  i procedury bezpiecznego odblokowania, konfiguracji TX, integracji F1–F8,
  echa TX oraz testów całej sekwencji. Samo API PTT nie jest bezpiecznym
  sterowaniem nadajnikiem. Nie jest podłączone do UI.
- PortAudio może blokować w sterowniku podczas zapisu i zamykania;
  żądanie zatrzymania nie przerywa już rozpoczętego wywołania. Przyszłe
  PTT OFF nie może czekać na wątek audio. Opróżnienie i deklarowane
  opóźnienie nie są sprzętowym potwierdzeniem ostatniej próbki.
- Fizycznego wyjścia audio, radia i Windows nie testowano.

### Postęp: anulowanie CAT PTT i blokada po błędzie

- [x] Żądanie OFF, jawne anulowanie oraz zmiana/rozłączenie sesji unieważniają
  oczekujące PTT ON przed przekazaniem do backendu. Każde odrzucone żądanie
  nadal zwraca wynik z jego identyfikatorem.
- [x] Jeśli ON zostało anulowane podczas wywołania backendu, po jego powrocie
  podejmowana jest próba OFF, wynik jest nieznany, a kolejne ON zablokowane.
  OFF pozostaje dostępne; potwierdzenie backendu nie dowodzi fizycznego OFF.
- [x] Blokada po błędzie sterowania lub rozłączeniu przy możliwym ON przetrwa
  ponowne połączenie w tym samym kontrolerze. Przetestowano te przypadki
  atrapami, w tym odrzucone/niepewne OFF, oraz regresję utraty `rigctld`.
- Przeszły testy radia, CW, FSK i UI RTTY oraz wybrane scenariusze GTTY.
  Nowe przypadki PTT przeszły także w kompilacji bez Hamlib, PortAudio
  i codec2. Testów fizycznego radia i Windows nie wykonano.
- Wywołania backendu już rozpoczętego nie można przerwać; jeśli sterownik się
  zawiesi, kolejna próba OFF również może nie dojść do radia. Anulowanie
  samego ON nie zastępuje niezależnego żądania OFF ani interlocku.
- Blokada jest tylko w pamięci kontrolera i znika po jego zniszczeniu lub
  restarcie procesu. Nie ma jeszcze procedury potwierdzenia fizycznie
  bezpiecznego stanu i odblokowania; nie wolno traktować restartu jako
  takiego potwierdzenia. W tym kroku koordynator TX i integracja z `Esc`
  jeszcze nie istniały; późniejszy postęp opisano niżej.

### Weryfikacja `third_party`

- Obecne pliki źródłowe/nagłówkowe GTTY są potrzebne
  bezpośrednio lub przez zależności nagłówków dekodera, modulatora i bufora
  RX. Porównanie z lokalnym checkoutem przypiętego commitu wykazało zgodność.
  Pozostają w `third_party/gtty` wraz z informacją o pochodzeniu i licencji;
  uruchomiony GTTY ani osobny checkout nie są potrzebne do kompilacji.
- Ich usunięcie wymaga zastąpienia lub wydzielenia innej implementacji DSP;
  samo przeniesienie katalogu nie usuwa obowiązków licencyjnych.

### Postęp: zmiana trybu CAT

- [x] Dodać do istniejącego kontrolera asynchroniczne ustawianie trybu
  wybranego VFO przez ten sam backend Hamlib oraz atrapę radiową. Osobny
  wynik zawiera identyfikator żądania, tryb, VFO i informację o błędzie.
- [x] Rozróżnić odrzucenie przed wywołaniem backendu, potwierdzenie przez
  backend oraz nieznany wynik błędu backendu. Potwierdzenie nie dowodzi
  rzeczywistej zmiany w radiu; niezależny odczyt trafia do snapshotu.
- Testy sprawdziły kolejność i identyfikatory żądań, walidację, osobne VFO,
  Hamlib Dummy i nieznany wynik po utracie rigctld. Aplikacja i testy
  radio/RTTY przeszły z Hamlib; testy radia przeszły też bez Hamlib.
- W tym kroku API nie było jeszcze podłączone do sekwencjonowania ani GUI;
  późniejszą obsługę anulowania i eksperymentalną sesję opisano niżej.
  Radia fizycznego ani Windows nie testowano.

### Postęp: anulowanie trybu i eksperymentalna sesja AFSK

- [x] Unieważniać oczekujące zmiany trybu przy anulowaniu i zmianie sesji
  radia. Wynik zmiany anulowanej podczas wywołania sterownika jest nieznany,
  a kolejne PTT ON zostaje zablokowane w bieżącym kontrolerze.
- [x] Dodać eksperymentalną sekwencję SO1R: przygotowanie audio, zmianę i
  odczyt trybu radia A, PTT ON, lead, nadanie, opróżnienie, margines
  obejmujący deklarowane opóźnienie audio oraz PTT OFF. Śledzić częstotliwość
  i fokus, limity czasu, błędy oraz stan wymagający odzyskiwania.
- [x] Anulowanie żąda zatrzymania audio i niezależnie wysyła PTT OFF, bez
  oczekiwania na zablokowane wyjście audio. Testy atrap obejmują opóźnienia,
  zablokowane ON/tryb/zapis, timeout, zmianę częstotliwości, błąd audio i OFF.
- Na Linux przeszła kompilacja oraz zestawy RTTY, radia, CW i OTRSP.
  Sesję sprawdzono również bez Hamlib i PortAudio; sesja i OTRSP przeszły
  ASan/UBSan. Wybrane nowe testy zmiany trybu radia też przeszły sanitizer.
- Pełny `radio_tests` z ASan zgłosił powtarzalny heap-use-after-free w
  `setlocale`, wywołanym z `libhamlib.so` podczas otwierania rigctld.
  Zwykły test bez sanitizera przeszedł; przyczyna wymaga dalszej analizy.
- Sekwencja **nie jest podłączona do interfejsu ani makr**. Nie zapewnia
  jeszcze arbitrażu z CW/GTTY, interfejsu odzyskiwania, echa TX ani
  integracji `Esc`; nie jest gotowym torem TX. Późniejsze, ograniczone
  zabezpieczenie stanu opisano poniżej.
- Wyniki CAT przenoszą znacznik klienta, a sesja sprawdza go wraz z ID,
  kierunkiem PTT oraz trybem/VFO. Test wykazuje, że odpowiedź innego klienta
  z takim samym ID nie uruchamia audio. Same znaczniki nie zapewniają
  wyłączności ani arbitrażu; rezerwację tego kontrolera opisano poniżej.
- Timer programowy zależy od pętli zdarzeń i nie zastępuje niezależnego
  interlocku ani limitu czasu radia. Wywołany sterownik może się zawiesić,
  późno zmienić tryb lub PTT; OFF może wtedy również pozostać w kolejce.
  Odczyt CAT i czas audio nie potwierdzają fizycznego stanu radia.

### Postęp: stan bezpieczeństwa eksperymentalnej sesji AFSK

- [x] Przed rozpoczęciem sesji wymagać istniejącego, jawnie potwierdzonego
  stanu bezpieczeństwa i atomowo zapisać stan aktywny. Brak pliku, jego
  uszkodzenie lub błąd blokady/zapisu blokują sesję przed otwarciem audio.
  Sesje współpracujące przez ten sam lokalny katalog używają wspólnej blokady.
- [x] Po poprawnym zakończeniu i rozliczeniu operacji audio/CAT zapisać stan
  czysty. Niepewny wynik, timeout, zniszczenie aktywnej sesji lub awaria
  procesu pozostawiają blokujący stan aktywny; błąd zapisu stanu czystego
  oznacza konieczność odzyskiwania. API potwierdzenia wymaga osobnego
  sprawdzenia fizycznego przez wywołującego.
- Testy atrap obejmują konkurujące próby blokady, nieznany stan PTT, błąd zapisu,
  zniszczenie sesji podczas zablokowanego ON oraz osobny proces zakończony
  bez sprzątania. Zestaw sesji przetestowano na Linux z Hamlib i PortAudio,
  bez obu bibliotek oraz z ASan/UBSan. Nie używano radia.
- To **nie jest ogólny arbiter TX ani gotowa procedura operatorska**:
  CW, GTTY, inne połączenia CAT i inne procesy mogą ominąć tę blokadę. Sesja
  i potwierdzanie nie są podłączone do GUI; wspólny katalog musi wskazać
  wywołujący. Nie wolno potwierdzać bezpieczeństwa, dopóki wywołania
  sterowników mogą jeszcze wykonać późne ON lub zmianę trybu.
- Plik i blokada zakładają niezmieniany przez inne programy lokalny katalog.
  Operacje na plikach są synchroniczne i mogą opóźnić wątek wywołujący;
  przyszła integracja GUI musi uwzględnić ich czas oraz błędy.
  Mechanizm nie dowodzi fizycznego PTT OFF, nie jest interlockiem i nie
  gwarantuje trwałości po utracie zasilania lub awarii systemu plików.
  Awaria aplikacji i zachowanie atrap nie potwierdzają działania sprzętu.

### Postęp: rezerwacja kontrolera CAT dla sesji AFSK

- [x] Sesja rezerwuje swój `RadioController`, a kontroler odrzuca konkurujące
  strojenie, fokus, reconnect/disconnect, zmianę trybu i PTT ON. GUI pokazuje
  odrzucone żądania sterowania. Zewnętrzne żądanie PTT OFF pozostaje dostępne,
  przerywa sesję i anuluje oczekujące ON.
- [x] Po rezerwacji unieważniać oczekujące ON/zmiany trybu i wysłać barierę
  do wątku radia. Rozpoczęta operacja kończy się przed barierą; dopiero świeży
  odczyt i stan bez zgłoszonego PTT/niepewności pozwalają sesji ustawić tryb.
  Timeout bariery lub nieznany stan pozostawia rezerwację i blokadę odzyskiwania.
- Testy atrap obejmują równoczesne sesje, odrzucanie poleceń, zewnętrzne OFF
  także podczas zablokowanego ON, wcześniej rozpoczęte ON, timeout bariery,
  radio już zgłoszone jako nadające oraz zmianę częstotliwości poza kontrolerem.
  Przeszły testy sesji z ASan/UBSan i w konfiguracji bez Hamlib/PortAudio.
- Rezerwacja jest kooperacyjna, związana z jednym kontrolerem i jego wątkiem.
  Nie obejmuje CW, GTTY, innego kontrolera, innych procesów ani fizycznych
  elementów sterowania radia. Stan PTT i odczyt CAT nie są potwierdzeniem
  fizycznym. Po niepewnym stanie pozostaje aktywna także po zniszczeniu sesji;
  operatorska procedura odzyskiwania i bezpieczna integracja GUI są nadal
  niezrealizowane. Natywne TX nie jest udostępnione.

### Postęp: konfiguracja eksperymentalnego AFSK TX

- [x] Dodać oddzielny zapis i odczyt konfiguracji wyjścia, przebiegu AFSK,
  alfabetu, trybu CAT i czasów. Walidacja odrzuca m.in. niekompletne dane,
  ułamkowe pola całkowite, niezgodne częstotliwości próbkowania, niepoprawne
  częstotliwości i przekroczone limity czasu.
- [x] Dodać dialog ustawień z asynchronicznym wyszukiwaniem wyjść i wyborem
  kanału; brak urządzenia, niejednoznaczną nazwę i błędy enumeracji zgłaszać
  jawnie. Dodać tłumaczenia oraz instrukcje.
- Na Linux zbudowano aplikację; testy ustawień i dialogu oraz zestawy
  `rtty_ui_tests`, `rtty_session_tests`, `rtty_output_tests` i
  `rtty_transmitter_tests` przeszły. Testy ustawień i dialogu przeszły też
  bez PortAudio i Hamlib, w tym zgłaszanie braku backendu. Testy urządzeń
  używają atrap.
- To wyłącznie zapis konfiguracji: nie uruchamia sesji, nie udostępnia
  natywnego TX i nie zmienia nadawania przez GTTY. Parametry urządzenia
  muszą zostać ponownie sprawdzone przy późniejszym uruchomieniu TX.
  Dalsze zadania obejmują arbitraż CW/GTTY, odzyskiwanie, bezpieczną
  integrację TX/makr/Esc i FSK oraz testy sprzętowe i na Windows.

### Postęp: generator próbek AFSK

- [x] Dodać niezależny od Qt i urządzeń generator skończonego przebiegu
  wykorzystujący modulator GTTY: Baudot ITA2/USTTY, preambuła LTRS,
  baud, mark/shift/reverse, 1/1,5/2 bity stopu, USOS, poziom,
  końcowy mark i wygaszenie. Obsługuje fragmentaryczne pobieranie próbek.
- [x] Przed generowaniem sprawdzać parametry i cały tekst; normalizować
  małe litery oraz CRLF, odrzucać nieobsługiwane znaki i zbyt długi tekst.
  Zaakceptowany tekst nie jest echem TX ani potwierdzeniem odtworzenia.
- [x] Przetestować syntetyczne ramki i częstotliwości, długość przebiegu,
  dekodowanie 45,45/75 baud, reverse, 12/48 kHz, granice buforów,
  warianty alfabetu i błędne dane.
- Kompilacja aplikacji i testy RTTY przechodzą z PortAudio oraz bez niego;
  wybrane testy dotychczasowej integracji GTTY również przechodzą.
- Nie dodano wyjścia audio, diddle, echa TX, ustawień nadajnika,
  sekwencjonowania PTT ani integracji z radiem. Ten etap nie umożliwia
  nadawania; wymagane pozostają testy na sprzęcie i w Windows.

### Postęp: strumieniowy generator diddle

- [x] Dodać strumieniowy generator AFSK z bezczynnością LTRS, możliwością
  dodawania kolejnych fragmentów i ograniczoną kolejką kodów. Każdy fragment
  przechodzi pełną walidację przed dodaniem; błędny lub za długi nie jest
  częściowo przyjmowany.
- [x] Po żądaniu zakończenia odrzucać nowy tekst, dokończyć oczekujące
  znaki i rozpoczęty znak diddle, a następnie wygenerować końcowy mark i
  wygaszenie. Zastosowano zachowawczy margines do długości całej ramki,
  dlatego końcowy mark może być dłuższy niż sam skonfigurowany.
- [x] Podłączyć eksperymentalny strumień do nadajnika audio z osobnym
  przygotowaniem, startem, dopisywaniem tekstu i zakończeniem. Żądanie
  zakończenia nie czeka na zablokowany zapis sterownika.
- Testy syntetyczne sprawdzają transmisję kolejnych fragmentów, przejście
  między cyframi a LTRS, limity, różne rozmiary buforów oraz kończenie
  rozpoczętej ramki przy 45,45/75 baud i 1/1,5/2 bitach stopu. Zestawy
  AFSK i nadajnika audio przeszły ASan/UBSan bez opcjonalnych backendów.
  Test wyjścia używa atrapy, w tym zablokowanego zapisu i anulowania.
- Strumień podłączono do eksperymentalnej sesji AFSK: można rozpocząć
  transmisję z tekstem lub bez niego, dopisywać fragmenty i zakończyć ją
  po opróżnieniu kolejki. Sesja stosuje istniejące sekwencjonowanie CAT/PTT,
  limit czasu, anulowanie i blokadę niepewnego stanu. Testy z atrapami
  obejmują zakończenie, dopisywanie przy zablokowanym wyjściu, limit PTT
  i ponowne użycie; zestawy sesji i nadajnika przechodzą także ASan/UBSan
  bez opcjonalnych backendów.
- Nie podłączono strumienia do interfejsu ani makr. Przyjęcie tekstu nie jest
  potwierdzeniem odtworzenia sygnału. Kooperacyjna rezerwacja sesji nie
  obejmuje CW, GTTY ani innych połączeń; zablokowane wywołanie sterownika
  może nadal opóźniać zamykanie. Fizyczne PTT i sprzęt nie były testowane.

### Postęp: dane do echa wyjścia

- [x] Udostępnić przez sesję ograniczony bufor tekstu z rozliczaniem
  pominiętych znaków. AFSK zgłasza początek kodu po przyjęciu fragmentu
  próbek przez wyjście audio, UART po przyjęciu kodu przez sterownik,
  a DTR/RTS po upływie zaplanowanego czasu ramki. Baudot FIGS/LTRS i
  przejścia między fragmentami są dekodowane z rzeczywistych kodów wyjścia.
- To **nie jest potwierdzenie** odtworzenia audio, stanu pinów ani emisji RF;
  po błędzie lub anulowaniu faktyczny sygnał może się różnić. Błędy zapisu
  nie są przedstawiane jako pomyślne wysłanie kodu.
- Testy sprawdziły pusty stan przed startem, tekst i CRLF, strumienie,
  błędny zapis, odbiór danych przez sesję obu FSK, zachowanie nieodebranego
  tekstu między transmisjami oraz jawne przepełnienie.
  Cztery zestawy AFSK/FSK/nadajnika/sesji przeszły również z ASan/UBSan
  oraz w konfiguracji bez PortAudio.
- [x] Przygotować w panelach widok niepotwierdzonego postępu TX i sprawdzić
  go z atrapami radia i audio.
- [ ] Podłączyć widok do sesji operatorskiej oraz zaimplementować sterowanie
  operatora, makra i Esc.

### Postęp: wstępna bramka CW/GTTY

- [x] Dodać kooperacyjną bramkę dla natywnej sesji i ścieżek CW/GTTY w
  loggerze. Zajęta rezerwacja blokuje CW/GTTY, a niepewne zakończenie
  zatrzaskuje blokadę. Wykorzystanie CW lub GTTY w danym procesie blokuje
  późniejsze natywne TX do restartu i niezależnej kontroli bezpieczeństwa.
- [x] Sprawdzić atrapami zakończenie, timeout PTT, brak stanu bezpieczeństwa,
  równoległe sesje i zniszczenie sesji podczas nierozliczonego PTT ON.
- [ ] Uzupełnić arbitraż o pozostałe zmiany konfiguracji radia, OTRSP,
  SO2R/SO2V i pracę sieciową przed podłączeniem sesji operatorskiej.
- [x] Unieważniać snapshot dla już istniejących sesji po żądaniu ponownego
  połączenia lub rozłączenia oraz odrzucać spóźnione snapshoty z wcześniejszej
  generacji połączenia. Sprawdzono to testami z atrapą radia.
- Bramka jest dobrowolna dla eksperymentalnego API sesji i nie obejmuje
  innych procesów, fizycznego PTT ani niepotwierdzonego stanu RF. Aplikacja
  nie tworzy jeszcze operatorskiej sesji TX, nie podłącza do niej bramki ani
  widoku postępu. Opóźnione wywołanie sterownika może nadal włączyć PTT po
  anulowaniu; limit programowy i CAT nie są niezależnym odcięciem.
- Stan zgłoszonego stanowiska FTDX10: antena 100 W, bez sztucznego obciążenia
  i automatycznego niezależnego ogranicznika TX. Ręczne odłączenie zasilania
  jest wyłącznie działaniem awaryjnym. Nie wykonano testów rzeczywistego TX;
  wymagają one odpowiedniego stanowiska i nadzoru operatora.

Odbiór: faktyczny sygnał AFSK, poprawne makra i sprawdzone PTT na sprzęcie.

## V. FSK i kolejne dekodery

- Priorytet operatorski: wyłącznie natywne RTTY, w tym FSK, makra F1–F8
  oraz strumieniowe wpisywanie w Ctrl+K. Zgłoszona konfiguracja używa DTR do
  FSK i CAT do PTT. Natywny nadajnik FSK nie jest jeszcze połączony z tymi
  wejściami; integracja z GTTY nie jest częścią bieżącego zadania.
- [ ] Wydzielić sterownik FSK GTTY dla UART/DTR/RTS tylko po zweryfikowaniu
  czasu ostatniego bitu, obsługi portów Linux/Windows i polaryzacji.
  Nie współdzielić tej samej linii z PTT.
- [ ] Dodać inne silniki GTTY tylko po pomiarach CPU/jakości oraz testach
  ich niezależnego uruchamiania. Ich konfiguracja i okna są oddzielne;
  połączenie wyników w jeden tekst nie zastępuje osobnych okien.
- [ ] SO2R/SO2V, TinyFSK z własnym PTT i inne nadajniki wymagają osobnej
  analizy arbitrażu oraz testów sprzętowych.

### Postęp: ramki sprzętowego FSK

- [x] Wydzielić wspólne kodowanie tekstu Baudot dla AFSK i FSK, z walidacją
  całej wiadomości, wariantami ITA2/USTTY, USOS, preambułą i normalizacją CRLF.
- [x] Przygotować pięciobitowe kody UART oraz logiczne symbole mark/space
  dla przyszłego kluczowania linii: start, 5 bitów od najmłodszego i stop
  o długości 1, 1,5 albo 2 bitów; czas wyrazić w jednostkach pół bitu.
- [x] Sprawdzić ramki, przełączenia liter/cyfr, walidację, polaryzację
  częstotliwości w syntetycznym sygnale i regresję generatora AFSK.
- Na tym etapie nie było jeszcze sterownika UART/DTR/RTS, polaryzacji
  elektrycznej, zarządzania portem, TinyFSK, koordynatora PTT ani interfejsu
  nadawania; późniejszy postęp opisano poniżej.
  Logiczną ramkę należy traktować jako dane do nadania, nie potwierdzenie
  nadania; samo opróżnienie bufora UART nie dowodzi końca ostatniego bitu.
  Funkcja nie otwiera portu i nie steruje sprzętem.

### Postęp: czasowane wyjście linii FSK

- [x] Dodać niezależny od PTT nadajnik symboli mark/space przez wstrzykiwane
  wyjście, ze stałym zegarem monotonicznym i absolutnymi terminami półbitów,
  aby ułamkowy baud nie powodował narastającego błędu zaokrągleń.
- [x] Wykrywać przekroczenie dopuszczalnego opóźnienia i błędy linii,
  próbować ustawić mark po błędzie/przerwaniu oraz zablokować ponowny start
  po błędzie. Testy atrap obejmują przebieg, końcowy bit stopu, przerwanie,
  zablokowany zapis, przekroczenie terminu i nieudane ustawienie mark.
- Lokalne testy FSK i regresje RTTY przeszły na Linux; test FSK powtórzono
  pięciokrotnie oraz uruchomiono z ASan/UBSan bez PortAudio i codec2.
- Żądanie stop nie przerywa operacji sterownika; zapis zaplanowany przed
  żądaniem może rozpocząć się lub zakończyć po jego powrocie. Przyszłe PTT OFF nie
  może czekać na zablokowane wyjście. Ustawienie mark nie potwierdza stanu
  elektrycznego; nie oznacza również PTT OFF ani bezpieczeństwa nadajnika.
- Systemowy harmonogram i sterowniki nie gwarantują czasu rzeczywistego.
  Potrzebne są testy z rzeczywistymi adapterami, pomiar jitteru i weryfikacja
  na Linux i Windows przed udostępnieniem tego toru w interfejsie.

### Postęp: niskopoziomowe DTR/RTS

- [x] Dodać wyjście logicznego mark/space z wyborem polaryzacji, korzystające
  z jednego wybranego pinu DTR albo RTS na **już otwartym** uchwycie portu.
  Implementacja nie otwiera ani nie zamyka portu i nie ustawia drugiej linii.
- [x] Dodać obsługę błędów oraz odrzucanie niepoprawnego uchwytu i wybranego
  RTS zarządzanego przez sprzętową kontrolę przepływu. Na Linux sprawdzane
  są też prawa zapisu i dostępność linii modemowych; na Windows kod sprawdza
  odpowiednią konfigurację DTR/RTS. Uchwyt pozostaje własnością wywołującego.
- [x] Przetestować polaryzację i błędy atrapą, niepoprawny uchwyt oraz
  sprzętową kontrolę przepływu na pseudo-terminalu Linux, bez dostępu do
  rzeczywistego portu. Pseudo-terminal nie potwierdza działania linii DTR/RTS.
- Lokalnie przeszły testy radia i RTTY oraz FSK z ASan/UBSan bez PortAudio
  i codec2.
- To **nie jest jeszcze gotowy tor TX**: potrzebny jest właściciel portu,
  kontrola współdzielenia z CAT/CW/PTT, konfiguracja,
  koordynator i awaryjne OFF. Sam adapter nie potrafi dowieść wyłączności ani
  stanu elektrycznego; otwieranie lub zamykanie portu przez właściciela może
  przełączyć obie linie. Żadna linia tego portu nie może sterować PTT.
  Linux i Windows nie zostały sprawdzone z fizycznymi adapterami, a kod
  Windows nie był lokalnie kompilowany ani uruchamiany.

### Postęp: przygotowanie nadajnika FSK

- [x] Rozdzielić asynchroniczne przygotowanie linii od jawnego rozpoczęcia
  transmisji: przygotowanie ustawia idle mark, a stan `Prepared` oznacza
  gotowość do wywołania `start()`. Przed nim nie są wysyłane bity danych.
- [x] Obsłużyć przerwanie podczas przygotowania i oczekiwania, nieudane
  ustawienie idle oraz blokadę ponownego użycia po błędzie. Testy atrap
  obejmują także zablokowany sterownik i błąd zwrócony po anulowaniu.
- Przeszła kompilacja aplikacji i testy RTTY/radia na Linux oraz test FSK
  z ASan/UBSan. Sprzętu i Windows nie testowano.
- Zachowano wcześniejszy wariant `start(config, ...)`, który automatycznie
  przygotowuje i uruchamia transmisję; przyszły koordynator PTT musi używać
  oddzielnych `prepare()` i `start()`, a nie tego skrótu.
- Przygotowanie może zmienić stan elektryczny linii, a sukces sterownika nie
  potwierdza jej fizycznego stanu. Zapis zaplanowany przed `requestStop()`
  może rozpocząć się lub zakończyć po jego powrocie, zaś `stop()` i
  destruktor mogą czekać na zablokowany sterownik.
  Nie jest to integracja z PTT ani gotowy tor TX.

### Postęp: rezerwacje portów w procesie

- [x] Dodać współdzielony rejestr rezerwacji i objąć nim otwieranie portów
  przez CAT Hamlib, CW (linia szeregowa i Hamlib) oraz OTRSP, w tym testy
  połączenia. Istniejące usługi nadal mogą współdzielić swoje rezerwacje,
  ale kolidująca rezerwacja FSK jest odrzucana w obu kierunkach.
- [x] Na Linux identyfikować urządzenia znakowe według numeru urządzenia,
  dzięki czemu zwykłe dowiązania symboliczne do tego samego węzła kolidują.
  Nierozpoznana ścieżka używanego portu blokuje FSK; FSK wymaga bezwzględnej
  i rozpoznanej ścieżki. Multipleksery, takie jak `/dev/tty`, są nieznane.
- [x] Sprawdzić konflikty, zwalnianie rezerwacji, równoczesne żądania oraz
  działanie usług i testu OTRSP na pseudo-terminalu; zbudować aplikację.
- Przeszły testy OTRSP, CW i radia z Hamlib oraz bez niego, a test OTRSP
  również z ASan/UBSan na Linux. Sprzętu i Windows nie testowano.
- Rejestr jest wyłącznie kooperacyjny i działa w jednym procesie. Nie chroni
  przed GTTY, innymi procesami ani nieuczestniczącym kodem, nie dowodzi
  wyłączności czy bezpieczeństwa linii i nie rozpoznaje wszystkich aliasów
  fizycznych. Podmiana węzła, zmiana dowiązania lub ponowne podłączenie
  urządzenia może unieważnić identyfikację. Nie jest to systemowa blokada.
- Poza Linux rezerwacja FSK jest na razie odrzucana; istniejące porty mogą
  działać jak dotychczas. Rezerwacja nie otwiera portu i nie weryfikuje,
  czy urządzenie znakowe obsługuje modemowe linie szeregowe.
  Nadal potrzebny jest właściciel uchwytu, kontrola zmian urządzenia oraz
  bezpieczne otwieranie/zamykanie i koordynacja z PTT. FSK nie jest jeszcze
  połączone z tym rejestrem ani udostępnione operatorowi.

### Postęp: właściciel portu linii FSK na Linux

- [x] Dodać otwarcie uchwytu z rezerwacją FSK oraz przekazać jego własność
  do linii DTR/RTS. Rezerwacja i uchwyt pozostają aktywne do zniszczenia
  linii, po zakończeniu wątku nadajnika. Błędy otwarcia i walidacji są jawne.
- [x] Przed otwarciem sprawdzić potwierdzenie braku połączenia obu linii z PTT,
  tożsamość rozwiązanego urządzenia i ponownie porównać uchwyt po otwarciu;
  przed zmianą linii sprawdzać także ścieżkę i uchwyt. Testy używają atrap
  linii i pseudo-terminala, w tym zablokowanego sterownika i zmiany aliasu.
- Sama deklaracja wywołującego nie dowodzi okablowania. Otwarcie i zamknięcie
  mogą przełączyć DTR/RTS jeszcze przed weryfikacją uchwytu; zmiana urządzenia
  lub aliasu nadal może wywołać wyścig. Rezerwacja nie chroni przed innymi
  procesami ani wszystkimi aliasami i nie dowodzi bezpieczeństwa linii.
  Na tym etapie implementacja nie była połączona z interfejsem ani sesją TX;
  późniejszą eksperymentalną sesję opisano poniżej.
- Poza Linux właściciel jest niedostępny. Pseudo-terminal i atrapy nie
  potwierdzają działania pinów; testów rzeczywistych adapterów ani Windows
  nie wykonano.

### Postęp: eksperymentalna sesja FSK DTR/RTS

- [x] Wykorzystać wspólne sekwencjonowanie CAT/PTT, rezerwację kontrolera,
  blokadę bezpieczeństwa i limit czasu do skończonego FSK. Wątek nadajnika
  przygotowuje mark przed zmianą trybu radia; dane rozpoczynają się po
  potwierdzeniu CAT PTT i lead, a PTT OFF następuje po ukończeniu ramki
  i czasie tail.
- [x] Umożliwić otwarcie zarezerwowanego portu FSK w wątku nadajnika.
  Anulowanie nie czeka na sterownik i niezależnie żąda PTT OFF. Błąd linii
  po rozpoczęciu PTT blokuje dalsze TX; tekst przyjęty do kolejki nie
  potwierdza nadania.
- Aplikacja i testy sesji/FSK przeszły na Linux; te same zestawy przeszły
  ASan/UBSan bez opcjonalnych backendów. Atrapy sprawdziły tryb RTTY/RTTYR,
  kolejność PTT i danych, margines po ostatniej zmianie linii, odrzucanie
  błędnych parametrów, blokadę zapisu, błąd linii i anulowanie przy
  zablokowanym otwieraniu, limit PTT oraz kolizję sesji FSK/AFSK na jednym
  kontrolerze. Wybrane scenariusze powtórzono trzykrotnie.
- To nadal nie jest dostępny operatorowi tor TX: brak podłączenia do GUI,
  makr i pełnego arbitrażu CW/GTTY. Fabryka portu wymaga potwierdzenia, że
  żadna linia nie steruje PTT; samo potwierdzenie nie dowodzi okablowania.
  Otwarcie i zamknięcie może zmienić linie, sterownik może się zawiesić,
  a czasowane wyjście nie gwarantuje czasu rzeczywistego ani stanu
  elektrycznego. Brak prób fizycznych i testów Windows.

### Porównanie FSK: GTTY i IonoTTY

- GTTY steruje UART pięciobitowym albo czasuje DTR/RTS. Ogranicza liczbę
  bajtów wysłanych z wyprzedzeniem i szacuje zakończenie ramki; sama pusta
  kolejka sterownika nie dowodzi końca nadawania. Linuxowy `ftdi_sio`
  może przyjąć ustawienia bez fizycznego nadawania pięciu bitów.
- IonoTTY (commit `a06c17f2aff3ed6574bade4731a6527da9bb248c`,
  [FSK](https://github.com/ok2zaw/IonoTTY/blob/a06c17f2aff3ed6574bade4731a6527da9bb248c/win/fsk.h),
  [implementacja](https://github.com/ok2zaw/IonoTTY/blob/a06c17f2aff3ed6574bade4731a6527da9bb248c/win/fsk.c))
  używa w Windows kolejki około jednego znaku i zegara końca ramki.
  UART może korzystać z PTT na RTS/DTR. Echo w tym trybie poprzedza
  fizyczne nadanie i nie stanowi jego potwierdzenia.
- EasyFSK/TinyFSK przyjmuje tekst i sam koduje Baudot, czasuje sygnał
  oraz może sterować PTT i sekwencerem PA; stan gotowości i echo pochodzą
  z urządzenia. WinKeyer ma osobny protokół, kontrolę bufora i własne PTT.
  Nie należy traktować żadnego z tych urządzeń jak zwykłego UART/TXD ani
  równocześnie włączać dwóch niezależnych właścicieli PTT.
- GTTY i IonoTTY obsługują również dłuższe sesje TX, diddle, echo i
  przejście RX/TX. W loggerze CAT pozostaje po stronie istniejącego
  kontrolera, a nie drugiego niezależnego klienta sterującego radiem.

### Postęp: eksperymentalny UART/TXD

- [x] Dodać skończony nadajnik pięciobitowych kodów z asynchronicznym
  przygotowaniem, ograniczeniem wyprzedzenia do jednego kodu i obsługą
  anulowania, błędów oraz limitu czasu opróżnienia kolejki.
- [x] Połączyć go z eksperymentalnym koordynatorem CAT/PTT oraz dodać
  fabrykę portu Linux z rezerwacją, weryfikacją tożsamości i ustawień,
  odrzucaniem `ftdi_sio` oraz wymaganym potwierdzeniem izolacji PTT i
  fizycznej obsługi pięciu bitów przez wybrany UART.
- Lokalnie zbudowano aplikację i przeszły `rtty_fsk_tests` oraz
  `rtty_session_tests`, w tym testy atrap kolejki, anulowania, błędu
  zapisu, kolejności CAT/PTT i blokady po błędzie. Nie są to testy
  rzeczywistego sterownika ani adaptera.
- Program używa zaokrąglonego całkowitego baud i szacuje koniec ramki
  konserwatywnie po opróżnieniu kolejki. Dla 1,5 i 2 bitów stopu wymaga
  odstępu co najmniej dwóch bitów; sterownik i adapter mogą jednak stosować
  inne rzeczywiste parametry. Nie ma gwarancji rzeczywistej prędkości,
  fizycznej polaryzacji TXD, zakończenia ostatniego bitu ani końca RF.
  Otwarcie/zamknięcie może zmienić DTR/RTS; sama deklaracja operatora
  nie potwierdza okablowania.
- [ ] Zweryfikować faktyczne ramki, prędkość, polaryzację, opóźnienie
  USB, anulowanie i PTT na konkretnych adapterach i radiu; dodać Windows,
  sterowanie operatorskie, konfigurację i arbitraż.
  TX nadal nie jest dostępny operatorowi.

### Postęp: strumieniowe FSK z diddle

- [x] Dodać ograniczoną kolejkę kodów Baudot z atomową walidacją fragmentów
  i LTRS podczas bezczynności. Po żądaniu zakończenia odrzucać nowy tekst
  i wysłać pozostałe pełne znaki, łącznie z rozpoczętym znakiem diddle.
- [x] Podłączyć kolejkę do eksperymentalnych nadajników DTR/RTS i UART/TXD
  oraz sesji CAT/PTT. Limit czasu PTT i anulowanie nadal działają podczas
  strumieniowania. Sam tekst przyjęty do kolejki nie jest echem ani dowodem
  fizycznego nadania.
- Aplikacja oraz `rtty_fsk_tests` i `rtty_session_tests` przeszły na Linux.
  Atrapy obejmują kolejność i limit kolejki, błędny fragment, kończenie,
  oba typy wyjścia oraz limit czasu PTT. Nie wykonano testów sprzętowych ani
  Windows; nadal brak integracji z GUI/makrami, wyświetlania echa i pełnego
  arbitrażu.

### Postęp: konfiguracja CAT PTT

- [x] Dodać do ustawień CAT osobne dla radia A i B, domyślnie wyłączone
  zezwolenie na eksperymentalne CAT PTT. Zmiana obowiązuje po ponownym
  połączeniu; nie wysyła PTT ani nie zmienia działania GTTY.
- [x] Zapisywać ustawienie i odrzucać niepoprawne wartości jako wyłączone;
  zgłaszać błędy zapisu. Test UI obejmuje wartość domyślną, zapis, ponowny
  odczyt, rozdzielenie radii i niepoprawne dane.
- Nie jest to integracja operatorska TX: F1–F8 i Esc nadal obsługują GTTY,
  a natywne nadawanie nie jest dostępne. Nie zaimplementowano jeszcze
  bezpiecznego arbitrażu ani operatorskiej procedury odzyskiwania. Sprzętu
  i Windows nie testowano.

### Postęp: konfiguracja FSK

- [x] Dodać oddzielny dialog i trwały zapis parametrów przyszłego FSK:
  portu, DTR/RTS albo UART/TXD, polaryzacji linii, parametrów Baudot, trybu
  radia i czasów PTT. Limit spóźnienia jest używany tylko przez DTR/RTS.
- [x] Walidować dane i odrzucać niepełne lub niepoprawne ustawienia bez
  nadpisywania poprawnej konfiguracji. Dialog nie otwiera portu i nie
  zapisuje potwierdzenia fizycznego bezpieczeństwa.
- Przetestowano zapis/odczyt, błędne dane, walidację limitu i obsługę dialogu,
  także w kompilacji bez PortAudio.
  To wyłącznie konfiguracja: nie podłączono jej do sesji operatorskiej ani
  nie potwierdzono poprawności fizycznych połączeń lub transmisji.

### Postęp: zależności pakietów

- [x] Skrypty pakowania Linux/AppImage domyślnie wymagają PortAudio, codec2
  i libsamplerate; pozwalają jawnie wyłączyć audio lub kodek. Instalator
  zależności Debiana/Fedory uwzględnia odpowiednie pakiety deweloperskie.
- [x] Na Debianie zbudowano pakiet DEB i sprawdzono jego metadane: zależności
  obejmują wszystkie trzy biblioteki, a pakiet zawiera opis źródeł GTTY oraz
  licencję projektu. Pakietu nie instalowano ani nie uruchamiano.
- [x] Skrypt Windows konfiguruje PortAudio przez vcpkg, wymaga jego obecności,
  sprawdza DLL i dołącza informację licencyjną; kodek codec2 jest opcjonalny,
  ale skrypt nie instaluje jego zależności. Zmiany Windows i AppImage wymagają
  weryfikacji na platformie docelowej.
- [ ] Sprawdzić zawartość i informacje licencyjne wszystkich zależności
  dołączanych do AppImage i Windows oraz uruchomić rzeczywiste pakiety.

### Postęp: wiele dekoderów RX

- [x] Dodać GTTY Matched Normal, Correlator, ML i opcjonalny codec2
  równolegle z podstawowym Matched (Selective), każde z osobnym panelem RX.
- [x] Dodać trwały wybór dodatkowych silników i jawne odrzucanie nieznanych,
  powtórzonych lub niedostępnych opcji; zachować odczyt starszych ustawień.
- [x] Dodać osobne profile parametrów dla dodatkowych dekoderów z możliwością
  użycia ustawień wspólnych; zachować profile wyłączonych silników.
- [x] Sprawdzić syntetyczne sygnały, osobne okna i budowę z codec2 oraz bez.
- Lokalnie na Linux przeszły `rtty_tests`, `rtty_audio_tests` i
  `rtty_ui_tests` z codec2/PortAudio, bez codec2 oraz bez obu bibliotek.
  Zbudowano także aplikację z codec2 i PortAudio. CI i sprzęt nie były
  w tym kroku uruchamiane.
- [ ] Porównać jakość na rzeczywistych nagraniach i zmierzyć obciążenie CPU;
  przetestować urządzenia audio i Windows.
- Codec2 wymaga bibliotek codec2 i libsamplerate. ML nie używa ATC; codec2
  nie używa ATC i niezależnie śledzi częstotliwość także przy wyłączonym AFC.
  Wejście i częstotliwość próbkowania są wspólne, a XY pochodzi z głównego
  silnika. Testy syntetyczne
  nie dowodzą skuteczności w rzeczywistych warunkach.
- Źródła Correlator, ML i codec2 oraz resampler i nagłówki zgodności
  pochodzą z przypiętego GTTY. W codec2 dodano lokalnie `ready()` do
  wykrywania błędów inicjalizacji. Obecne `third_party/gtty` jest potrzebne
  do budowy; nie wymaga osobnego checkoutu ani uruchomionego GTTY.
- Osobne profile obejmują baud, mark/shift/reverse, AFC/ATC, squelch i
  USOS; nie zmieniają ograniczeń poszczególnych silników. Starsze ustawienia
  bez profili nadal korzystają z parametrów wspólnych. Testy obejmują różne
  prędkości w jednym strumieniu, konfigurację i zapis profili oraz sygnał
  w osobnym panelu. Na Linux przeszły pełne zestawy RTTY i wybrane regresje
  GTTY; testy RX/UI przeszły także bez PortAudio i Hamlib. Wybrane testy
  profili przeszły ASan/UBSan bez PortAudio, Hamlib i codec2. Nie potwierdza
  to jakości na nagraniach ani działania sprzętu.
- CI skonfigurowano do instalacji bibliotek codec2 i libsamplerate, ale
  pakowanie i informacje licencyjne zależności wymagają weryfikacji.
- **Pozostało FSK:** TinyFSK nie jest zaimplementowany, a UART/TXD i DTR/RTS
  mają eksperymentalną sesję i właściciela portu tylko na Linux, bez GUI.
  Konieczne są pozostałe sterowniki, testy i arbitraż portów/linii,
  potwierdzenie czasu końca bitu i arbitraż TinyFSK. Bez sprzętu nie można
  potwierdzić fizycznego kluczowania.

## VI. Weryfikacja i wydanie

- [ ] Testy jednostkowe dekodera/modulatora na syntetycznych sygnałach,
  nagraniach i przypadkach krawędziowych; testy wycieków i bezpieczeństwa
  wątków oraz testy regresji dotychczasowych funkcji.
- [ ] Testy UI: zmiana trybu, dwa okna, konfiguracja, osobne okna silników,
  ponowne otwarcie i przywracanie układu, błędy urządzeń i brak TX.
- [ ] Testy integracyjne z atrapami audio/CAT oraz ręczne próby ze sprzętem
  na Linux i Windows; zapisać model, konfigurację, wynik i pominięcia.
- [ ] Zaktualizować CMake, CI, pakiety i licencje zależności; zachować
  możliwość budowania bez opcjonalnej funkcji, jeśli jej biblioteki są
  niedostępne, z jawnym komunikatem w UI.
- [ ] Zaktualizować instrukcję, zrzuty, tłumaczenia i instrukcję awaryjnego
  zatrzymania. Gotowość każdego backendu opisać osobno.
