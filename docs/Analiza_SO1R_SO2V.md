# Analiza funkcji dla SO1R/SO2V

## Zakres

Porównanie obejmuje funkcje przydatne jednemu operatorowi pracującemu na jednym
radiu: SO1R (jeden kontekst roboczy) i SO2V (dwa VFO, dwa konteksty QSO, wspólne
radio). Nie traktuje funkcji Advanced SO2R, pracy wielooperatorskiej ani
sterowania dwoma niezależnymi nadajnikami jako wymagań dla tego zakresu.

Stan Contest Logger oceniono na podstawie bieżącego opisu funkcji, kodu i testów
w repozytorium. „Zaimplementowane” oznacza funkcję programową; nie oznacza
potwierdzenia działania na każdym modelu radia. Dokumentacja producentów opisuje
możliwości DXLog i N1MM, nie jest listą obowiązkowych wymagań ani gwarancją, że
każda funkcja pasuje do wszystkich zawodów.

## Porównanie

| Obszar pracy | DXLog / N1MM | Contest Logger | Ocena |
|---|---|---|---|
| Logowanie contestowe, dupe-check, wymiany, punktacja, mnożniki i eksport | Podstawowy zakres obu loggerów | Zaimplementowane, z definicjami contestów YAML, edycją i walidacją QSO oraz eksportem Cabrillo/ADIF | Zaimplementowane |
| Sterowanie radiem i SO1R | CAT, pojedynczy kontekst i bandmapa | Hamlib CAT, status radia, strojenie i formularz SO1R | Zaimplementowane programowo; zakres modeli wymaga testów sprzętowych |
| SO2V: niezależne konteksty i VFO | DXLog i N1MM obsługują dwa VFO/konteksty; DXLog opisuje też radia dual-RX i zależności od modelu | Dwa konteksty QSO, częstotliwości VFO, osobne bandmapy, zmiana fokusu CAT i sygnalizacja obsługi dual-RX | Zaimplementowane częściowo: brak sterowania subodbiornikiem i wyborem/połączeniem audio |
| Run/S&P, klawisze i automatyzacja | ESM, wiadomości, automatyczne przełączanie stanów i funkcje Run/S&P | Run/S&P, makra F1–F8, ESM CW, Auto CQ CW i zmiana na S&P po zmianie częstotliwości | Zaimplementowane; DVK głosowy i ESM dla emisji cyfrowych nie są dostępne |
| Rozpoznawanie znaków i duplikatów | Check Partial, dane SCP/prefill oraz kontrola podobnych znaków, m.in. N+1 w DXLog | Check callsign, sugestie częściowe z SCP/call history/logu, dupe i mnożniki | Częściowo: brak wyszukiwania podobnych znaków N+1 |
| Spoty, cluster i decyzje o zmianie pasma/VFO | Bandmapy, wiele źródeł spotów, filtrowanie i nawigacja spotami | Wielopołączeniowy cluster/skimmer, bandmapa, filtry, nawigacja oraz Needed QSO / Mult per pasmo i emisja | Główne funkcje zaimplementowane; brak ręcznej kolejki S&P przechowującej znak i częstotliwość |
| Tempo i wynik w trakcie zawodów | Bieżące tempo, statystyki per Run/S&P i możliwość porównania z celem | Rate, wykres QSO, podsumowanie pasm, punktów i mnożników | Częściowo: brak celu tempa/wyniku i porównania z logiem docelowym |
| RTTY i inne emisje cyfrowe | DXLog i N1MM opisują integrację z dekoderami, okna RX i przechwytywanie znaku/wymiany | Definicje contestów mogą zawierać RTTY, ale brak dekodera/modulatora i integracji z modemem | Brak |
| Keyer i urządzenia stacji | DXLog/N1MM opisują m.in. WinKeyer; rozbudowane sterowanie audio/PTT jest zależne od sprzętu | Keyer Hamlib, cwdaemon/UDP i Mock; OTRSP steruje TX/RX, pasmem, emisją i AUX; brak WinKeyer, DVK, sterowania subodbiornikiem, nagrywania contestu i rotatora | Częściowo; OTRSP wymaga testów sprzętowych, pozostałe integracje niezaimplementowane |
| Widmo jako pomoc w wyborze częstotliwości | DXLog opisuje widmo nakładane na bandmapę dla wspieranego radia/SDR | Brak źródła widma i widma w bandmapie | Brak, funkcja opcjonalna |

## Wnioski

Contest Logger ma już użyteczny rdzeń do SO1R i podstawowego SO2V. Największe
braki wpływające na tempo i poprawność pracy operatora to kontrola pomyłek
w znaku, praca z odkładanymi stacjami S&P oraz brak obsługi emisji cyfrowych.
W SO2V istotne jest odróżnienie fokusu formularza/VFO od sterowania tym, co
operator słyszy: obecny wybór fokusu CAT nie włącza subodbiornika ani nie
przełącza toru audio. Te ostatnie funkcje wymagają jawnego wsparcia modelu radia
lub kontrolera i prób sprzętowych.

## Finalna lista do implementacji

Priorytet oznacza kolejność względem zakresu SO1R/SO2V, a nie obietnicę terminu.

### P1 — praca operatorska bez wymagań sprzętowych

- [ ] **Dodać kontrolę N+1 dla znaku.** Wyszukiwać kandydatów w aktywnym logu,
  SCP i call history z odległością edycyjną najwyżej 1 (wstawienie, usunięcie,
  zamiana lub sąsiednia transpozycja). Pokazywać kandydatów i stan dupe/mult;
  nigdy nie podmieniać ani nie zatwierdzać znaku automatycznie. Kryterium:
  testy dla każdego rodzaju pomyłki, dokładnego trafienia, wielu kandydatów,
  dupe i braku dopasowania.
- [ ] **Dodać kolejkę notatek S&P.** Pozwalać zachować znak wraz z pasmem,
  częstotliwością, emisją i czasem, ponownie wybrać wpis, nastroić właściwe VFO
  i przenieść znak do formularza. Obsłużyć usuwanie i duplikaty oraz nie logować
  QSO bez jawnego działania operatora. Kryterium: testy SO1R i SO2V dla wyboru,
  strojenia, ponownego otwarcia logu i anulowania wpisu.

### P2 — istotne rozszerzenia programu

- [ ] **Dodać integrację emisji cyfrowych, zaczynając od RTTY.** Oddzielić
  interfejs dekodera od formularza; wyświetlać odebrany tekst, podświetlać
  dupe/mnożnik i pozwolić operatorowi kliknięciem przenieść znak/wymianę do
  pól. Zachować makra i ESM odpowiednie dla emisji. Pierwszy zakres powinien
  obejmować jeden dekoder i SO1R; SO2V oraz wiele okien RX dopuścić dopiero po
  potwierdzeniu ograniczeń audio/FSK. Odbiór nigdy nie zatwierdza QSO
  automatycznie. Przed wyborem integracji porównać przenośne API (np. FLDigi)
  z ograniczeniami platformowymi MMTTY.
- [ ] **Rozszerzyć sterowanie SO2V o subodbiornik i audio.** Dodać stan
  możliwości radia oraz sterowanie włączaniem subodbiornika i wyborem audio
  (fokus VFO, oba kanały lub nasłuch jednego VFO), niezależnie od fokusu
  formularza. Nie wysyłać komend nieobsługiwanych przez radio; zachować
  bezpieczny, jawny wybór VFO nadawczego. Kryterium: testy backendu Mock dla
  obsługiwanych/brakujących możliwości oraz macierz prób na radiach dual-RX
  i urządzeniach bez jednoczesnego odbioru.
- [ ] **Dodać provider WinKeyer.** Obsłużyć konfigurację portu, prędkość,
  kolejkę, przerwanie, zakończenie nadawania i rozłączenie. Kryterium: testy
  protokołu/providerów oraz próby z fizycznym keyerem przed deklaracją obsługi.
- [ ] **Rozwinąć statystyki tempa.** Dodać opcjonalny cel QSO/h i porównanie
  tempa lub wyniku z wczytanym logiem docelowym; wyraźnie odróżnić prognozę od
  oficjalnego wyniku contestu. Wartość tej funkcji potwierdzić na logach z
  różnymi długościami i przerwami pracy.

### P3 — opcjonalne integracje stacji

- [ ] **Dodać DVK/PTT i nagrywanie audio.** Ustalić wspierane interfejsy,
  peryferia i formaty; obsłużyć natychmiastowe przerwanie oraz bezpieczne
  wyłączenie PTT przy błędzie, rozłączeniu i zamknięciu programu. Dla SO2V
  sprawdzić, czy nagranie rozróżnia audio głównego i subodbiornika.
- [ ] **Ocenić widmo radiowe w bandmapie.** Wybrać wspierane API/model, zmierzyć
  opóźnienie i obciążenie oraz zachowanie po utracie źródła. Nie blokować
  podstawowej bandmapy, gdy widmo jest niedostępne.
- [ ] **Ocenić sterowanie rotatorem.** Wybrać protokół i zakres (kierunek
  krótką/długą drogą), dodać symulację oraz próbę sprzętową przed udostępnieniem
  sterowania z formularza lub spotu.

Poza tą listą pozostają Advanced SO2R, przełączanie anten i audio między dwoma
radiami, scenariusze dueling-CQ oraz funkcje wielostacyjne. Nie są warunkiem
kompletności SO1R/SO2V.

## Źródła

Dokumentacja producentów sprawdzona 26 listopada 2026 r. Funkcje produktów
zależne od wersji i konfiguracji sprzętu.

- [N1MM Logger+ — lista funkcji](https://n1mmwp.hamdocs.com/n1mm-features/) — SO2V,
  dwa VFO, ESM, bandmapa, check N+1, dekodery cyfrowe i keyer.
- [DXLog — Getting started](https://dxlog.net/docs/index.php?title=Getting_started) —
  SO1R/SO2V, Run/S&P, ESM, bandmapa i wymagania radia.
- [DXLog — Operating](https://dxlog.net/docs/index.php?title=Menu_Operating) —
  fokus VFO, subodbiornik i sterowanie operacyjne.
- [DXLog — Windows](https://dxlog.net/docs/index.php?title=Menu_Windows) —
  Check Partial/N+1, S&P, rate, bandmapa i okna cyfrowe.
- [DXLog — Radios and Peripherals](https://dxlog.net/docs/index.php?title=Radios_and_Peripherals) —
  różnice możliwości modeli radia i kontrolerów.
- [Contest Logger — funkcje zaimplementowane](../FUNKCJONALNOSCI.md) oraz
  [bieżące TODO](../TODO.md).