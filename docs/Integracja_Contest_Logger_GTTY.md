# Integracja Contest Logger i GTTY dla RTTY

Dokument opisuje obecny kod, a nie wszystkie funkcje planowane wcześniej.
Integracja wymaga
zmodyfikowanej wersji GTTY z tego samego zestawu zmian; wydanie pobrane
oddzielnie może nie obsługiwać wymaganych metod.

## Podział odpowiedzialności

```text
Contest Logger -------- CAT: częstotliwość i emisja --------> TRX
       |
       +---- XML-RPC ----> GTTY ---- audio/FSK i osobne PTT --> TRX
                             ^
TRX -------- audio RX -------+
```

| Zadanie | Program |
|---|---|
| Sterowanie częstotliwością, pasmem i emisją radia przez CAT | Contest Logger |
| Rozwinięcie makr, formularz QSO, numeracja i zapis łączności | Contest Logger |
| Sterowanie PTT, generowanie i dekodowanie RTTY | GTTY |
| Przekazywanie tekstu i kliknięć w odbiór | XML-RPC między programami |

Przed TX logger ustawia i odczytuje wybraną emisję CAT. Nie wybiera jej
automatycznie na podstawie ustawień modemu. GTTY nie powinno być jednocześnie
używane do sterowania CAT. Obecny zakres to lokalne SO1R, radio A i VFO A,
bez OTRSP, logu sieciowego i numerów rezerwowanych przez serwer. W tym
checkoutcie nie ma natywnego backendu RTTY ani wyboru między nim i GTTY.

## Wymagania i bezpieczeństwo

- Działające CAT radia A w loggerze, aktualny odczyt częstotliwości,
  wybrany VFO A i log RTTY w panelu A.
- Zmodyfikowane GTTY, modem RTTY, wejście odbiorcze oraz skonfigurowane
  wyjście AFSK lub FSK i PTT sterowane przez GTTY. Włączony serwer XML-RPC
  musi udostępniać `gtty.get_contest_clicks`, `gtty.transmit_text` i
  `gtty.live_start`, `gtty.live_append`, `gtty.live_end`.
- CAT w GTTY musi być wyłączony i zamknięty. Wyłącz także CAT PTT,
  **Rig mode on TX** i kluczowanie tekstem przez CAT. Skonfiguruj osobny
  port PTT DTR/RTS; kod dopuszcza też TinyFSK z jego własnym PTT. VOX,
  zewnętrzne PTT niekontrolowane przez GTTY oraz współdzielony port CAT/PTT
  nie są w tym interfejsie akceptowane.
- Nie uruchamiaj niezależnego nadajnika, innych klientów TX ani nie zmieniaj
  profilu GTTY w trakcie pracy. Blokada w GTTY sprawdza konfigurację przed
  zdalnym TX i podczas sesji live, ale nie jest sprzętowym interlockiem ani
  pełną blokadą lokalnych zmian. Otwarcie portu może chwilowo aktywować DTR/RTS.
- XML-RPC nie uwierzytelnia klientów. Używaj `127.0.0.1` albo zaufanej,
  odizolowanej sieci; nie wystawiaj portu do Internetu.
- Najpierw sprawdź konfigurację bez toru RF. Używaj niezależnego sprzętowego
  limitu czasu nadawania oraz ręcznego wyłącznika awaryjnego. Nie wykonano
  odbioru na fizycznym radiu ani testów PTT/RF lub Windows.

## Konfiguracja krok po kroku

1. Zbuduj oba programy zgodnie z ich instrukcjami budowania. W GTTY użyj
   źródeł zawierających wymienione wyżej metody.
2. W GTTY ustaw znak stacji, urządzenie audio RX, wyjście AFSK/FSK i osobny
   PTT. Wybierz modem RTTY, wyłącz sterowanie radiem i jego zmianę trybu
   przy TX. W **Preferences → Integration** włącz serwer XML-RPC; domyślnie
   jest to `127.0.0.1:7362`.
3. W loggerze skonfiguruj i połącz **Radio → Radio A CAT settings…**.
   W panelu A otwórz log z emisją `RTTY`. Częstotliwością i pasmem steruj
   z loggera.
4. W **Radio → GTTY RTTY interface…** włącz **Enable GTTY XML-RPC**,
   ustaw host i port GTTY oraz **Radio CAT mode for RTTY**. Dostępne są
   `USB`, `LSB`, `PKTUSB`, `PKTLSB`, `RTTY` i `RTTYR`. Dla AFSK zwykle
   używa się USB/LSB albo odpowiedniego trybu DATA, a dla FSK RTTY/RTTYR.
   Dobierz konkretną emisję i wstęgę do radia, okablowania i ustawień GTTY;
   aplikacja nie potwierdza ich poprawności na podstawie sygnału.
5. Sprawdź status połączenia i logiczny RX, a następnie skonfiguruj makra
   przez **Options → CW/RTTY function key messages...** albo prawym
   przyciskiem na danym Fn. Są one wspólne z CW.
6. Zweryfikuj połączenia i działanie bez RF. Dopiero po osobnej bezpiecznej
   weryfikacji sprzętu i warunków pracy rozważ test na sztucznym obciążeniu
   i małej mocy.

## Obsługa

- **F1–F8:** logger rozwija m.in. `{CALL}`, `{MYCALL}`, `{SENT}` i `{SERIAL}`
  w bieżącym kontekście i wysyła gotowy tekst do GTTY. Nie uruchamia makra
  GTTY. Jeżeli nie da się rozwinąć wymaganego pola, wiadomość nie jest
  wysyłana. Przycisk lub skrót może zostać odrzucony, gdy GTTY jest zajęte,
  kontekst zmienił się lub radio nie potwierdziło trybu CAT.
- **Ctrl+K:** wpisywane znaki są przekazywane w miarę pisania; `Enter`
  żąda zakończenia po opróżnieniu kolejki. Nie zakładaj, że edycja pola
  cofnie znaki już przekazane do GTTY.
- **Esc** lub **Radio → Abort GTTY transmission** żąda przerwania.
  Potwierdzenie żądania ani logiczny `RX` nie dowodzą fizycznego PTT OFF.
- Dwuklik znaku lub pola wymiany w oknie odbioru GTTY może wypełnić
  odpowiednie pole loggera. Klasyfikacja po `599`/`5NN` jest heurystyczna;
  sprawdź wartości przed zapisem QSO. Pojedyncze kliknięcie pozostaje
  operacją GTTY.

Przy aktywnym lub niepewnym TX logger blokuje swoje operacje strojenia
CAT radia A. Nie blokuje fizycznych manipulatorów radia ani działań innych
programów. GTTY ogranicza sesję live do 10 s po wykryciu opróżnienia kolejki
lub 120 s od startu, także podczas końcowego opróżniania. Limit może
przerwać długi tekst. Nie dotyczy on ogólnie wszystkich transmisji makr.
Jest realizowany w pętli GUI GTTY, a nie przez niezależny watchdog.

## Błędy i stan niepewny

| Objaw | Postępowanie |
|---|---|
| GTTY nie łączy się lub nie obsługuje interfejsu | Sprawdź zmodyfikowaną wersję, serwer XML-RPC, host i port. Nie ma automatycznego przełączenia na inny modem. |
| TX odrzucony przed startem | Sprawdź RTTY w GTTY i logu, radio A/VFO A, aktualność CAT, wybraną emisję, zajętość bufora oraz konfigurację CAT/PTT i wyjścia GTTY. |
| Brak potwierdzenia emisji CAT | Sprawdź, czy radio i backend Hamlib obsługują wybrany tryb i jego odczyt; samo wysłanie polecenia nie wystarcza. |
| Timeout, utrata połączenia, błąd lub restart podczas TX | Wynik może być nieznany. Nie wysyłaj tekstu ponownie w ciemno; postępuj według procedury poniżej. |
| Logiczny RX, ale radio nadal nadaje | Zatrzymaj nadajnik ręcznie i sprawdź fizyczną linię PTT. Stan programowy nie jest pomiarem urządzenia. |

W stanie niepewnym zatrzymaj GTTY, odczekaj na zakończenie zaległego
polecenia CAT i fizycznie sprawdź PTT oraz emisję radia. Następnie wybierz
**Radio → Acknowledge uncertain GTTY TX…** i uruchom GTTY ponownie przed
kolejnym TX. Znacznik niepewności jest zapisywany także na czas restartu
loggera. Błąd lub timeout żądania nie gwarantuje anulowania operacji już
rozpoczętej.

## Interfejs i testy

Logger najpierw sprawdza `modem.get_mode`, następnie ustawia CAT i oczekuje
odczytu. Makro przekazuje przez `gtty.transmit_text`; dla Ctrl+K używa
`gtty.live_start`, `gtty.live_append`, `gtty.live_end`. Przerwanie żąda
`main.abort`, a `main.get_trx_state` odczytuje wyłącznie logiczny stan.
Tekst jest literalny; sekwencje makr GTTY nie są interpretowane. Odpowiedź
XML-RPC oznacza obsłużenie żądania, nie potwierdzenie transmisji RF.
Interfejs live nie ma identyfikatorów sesji klienta ani deduplikacji.

Przykłady dla istniejących, skonfigurowanych katalogów build w Linux:

```sh
# W katalogu GTTY
cmake --build build --target gtty test_fldigi_rpc test_xmlrpc
ctest --test-dir build --output-on-failure -R '^test_(fldigi_rpc|xmlrpc)$'

# W katalogu contest_logger
cmake --build build/debug --target contest_logger ui_tests radio_tests
ctest --test-dir build/debug --output-on-failure -R '^radio_tests$'
GTTY_FLDIGI_TEST_SERVER="$(realpath ../GTTY/build/tests/test_fldigi_rpc)" \
  QT_QPA_PLATFORM=offscreen build/debug/ui_tests realGttyRpcInterop gttyLiveInput
```

Ostatnia komenda uruchamia rzeczywisty serwer XML-RPC GTTY z **atrapą**
modemu i PTT, bez urządzeń RF. Testy nie potwierdzają synchronizacji
fizycznego PTT, jakości sygnału ani odporności na awarię sterownika.
W środowisku testowym Linux pełny zestaw UI zaliczył 157 przypadków;
testy radia przechodziły zarówno z Hamlib, jak i bez niego. Nie oznacza to
odbioru sprzętowego.

## Przegląd zmian w repozytorium GTTY

Stan drzewa roboczego z 2027-01-01; status może się zmienić po kolejnych
modyfikacjach.

**Zmodyfikowane pliki śledzone, bezpośrednio wykorzystywane przez obecną
integrację:**

| Plik GTTY | Powiązanie |
|---|---|
| `docs/integrations.md` | Kontrakt obecnych metod, konfiguracja i ograniczenia. |
| `src/core/net/fldigi_rpc.h` | Interfejs hosta, stan i limity sesji live. |
| `src/core/net/fldigi_rpc.cpp` | Metody TX/live, sprawdzenie CAT/PTT, limity i abort. |
| `src/gui/main_window_rpc.cpp` | Powiązanie RPC z GUI i nadajnikiem oraz obsługa timeoutów. |
| `tests/test_fldigi_rpc.cpp` | Testy RPC, atrapowy host i serwer interoperacyjny. |

Usunięto wcześniejsze nieśledzone pliki eksperymentalnego `logger_tx_v1`
i alternatywnego dispatchera, które nie były używane przez aktualną integrację
ani zadeklarowane w obecnych plikach CMake. Pozostałe po wcześniejszym buildzie
pliki wykonywalne w katalogu `build` nie dowodzą, że odpowiadające im cele
nadal są konfigurowane lub że kod jest włączony do aplikacji.
