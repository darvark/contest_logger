# TODO — dalszy rozwój

Zrealizowane funkcje są zebrane w [FUNKCJONALNOSCI.md](FUNKCJONALNOSCI.md). Ta lista obejmuje wyłącznie dalsze prace i znane ograniczenia.

Priorytety:

- **P1** — poprawność danych lub zachowanie wymagane do bezpiecznej pracy.
- **P2** — istotne usprawnienia przed szerszym użyciem.
- **P3** — dalszy zakres rozwoju loggera.

Zadania są podzielone według zależności od sprzętu: sekcja programowa obejmuje prace możliwe do wykonania i testowania bez podłączania radia, a sekcja sprzętowa wymaga urządzenia, kontrolera lub walidacji na rzeczywistej stacji. Część zadań w tej drugiej sekcji ma również etap programistyczny.

## Zmiany programowe i sieciowe

### P1 — poprawność i spójność danych

- [ ] **Zweryfikować pozostałe błędy CI niezwiązane z UI.** W jednym z wcześniejszych przebiegów Ubuntu test synchronizacji przekroczył limit oczekiwania 5 s. Zgłoszony przez ASan heap-use-after-free w `setlocale` odtworzono w Hamlib 4.6.2; job sanitizerów korzysta teraz z Hamlib 4.7.2 zawierającej poprawkę. Starsze biblioteki systemowe nadal wymagają aktualizacji. Potwierdzić wyniki w kolejnym przebiegu CI.
- [ ] **Zweryfikować definicje contestów z aktualnymi regulaminami.** Audyt profili i źródeł wykazał i naprawił reguły punktacji IARU HF, EUDX i WAG; dodano przypadki referencyjne oraz obsługę mnożnika z pierwszej litery DOK (w tym specjalnych DOK z cyframi na początku i wykluczeniem NM). Dodano role-specific profile ARRL DX dla entrantów W/VE (stan/prowincja, moc i DXCC per band); dotychczasowe profile pozostają dla entrantów DX. ARRL 10m ma teraz klasy wymiany i mnożników zależne od klasy stacji, dodano profil ARRL RTTY Roundup, EUDX ogranicza regiony do FR20/NL13, a IARU wymusza dokładnie jeden odebrany wariant wymiany. Testy sprawdzają wiersz QSO Cabrillo dla wszystkich 24 YAML-i oraz klucz duplikatu. Nie jest to pełna certyfikacja: pozostają walidacja DXCC/krajów EUDX, ograniczenia kategorii IARU, niezależne przypadki wszystkich gałęzi punktacji/mnożników, pełna kwalifikowalność i eksport WAE oraz potwierdzenie eksportu przez organizatorów. Szczegółowy status i źródła: [audyt regulaminów](docs/Walidacja_definicji_zawodow.md). Źródła: [ARRL IARU HF](https://contests.arrl.org/ContestRules/IARU-HF-Rules.pdf), [EUDX](https://www.eudx-contest.com/rules/), [DARC WAG 2026](https://www.darc.de/der-club/referate/conteste/wag-contest/en/rules/).
- [ ] **Rozszerzać silnik reguł contestowych tylko pod zweryfikowane przypadki.** Dodano porównanie własnej i odebranej strefy ITU, warunek obecności pola wymiany, mnożnik z pierwszej litery odebranej wymiany oraz listę wykluczanych wartości dla DXCC/country multiplier. Zastosowano je m.in. w IARU/EUDX/WAG, role-specific profilach W/VE ARRL DX i profilach ARRL 10m zależnych od klasy korespondenta. Nie dodawać kolejnych wyjątków ani ograniczeń zmian pasma/kategorii bez konkretnych przypadków regulaminowych, walidacji definicji i zachowania istniejących logów.

### P2 — synchronizacja sieciowa i eksploatacja

- [ ] **Przywrócić brakujące elementy interfejsu spotów i podpowiedzi.** Edytor blacklisty i szczegóły źródeł agregowanych spotów nie są dostępne w obecnej bandmapie; sugestie znaków są teraz tylko w panelu Check partial, bez dawnego wyboru z klawiatury w polu Call.
- [ ] **Rozszerzyć i zweryfikować koordynację TX.** Obecna dzierżawa obejmuje CW nadawane przez logger, jedno zajęcie pasma na serwer i 10-sekundowe wygasanie; nie obejmuje ręcznego PTT, starszych klientów ani zewnętrznych aplikacji. Ocenić reguły priorytetu i zakres blokowanych stacji oraz dalsze scenariusze awarii, długiego TX, restartu i podziału sieci przed szerszym użyciem. Nie traktować mechanizmu jako sprzętowego interlocka.
- [ ] **Udostępnić uwierzytelniony tryb synchronizacji w GUI i serwerze CLI.** Bieżący trusted TCP nie szyfruje ruchu ani nie uwierzytelnia klientów; role i ścieżka TLS/token istnieją tylko jako niedostępny wariant legacy. Ocenić możliwość bezpiecznego dokończenia tej ścieżki, skonfigurować ją w obu aplikacjach i przetestować role read/write/admin, odrzucanie niezaufanych klientów oraz migrację konfiguracji. Do czasu wdrożenia nie przedstawiać trusted TCP jako trybu bezpiecznego poza zaufaną LAN/VPN.
- [ ] **Rozszerzyć testy awaryjne synchronizacji.** Tryb trusted ma test restartu serwera z trwałym outboxem, ponownego wysłania operacji i zgodności kursora/QSO trzech klientów, reconnectu po niedostępności, utraty odpowiedzi po commicie oraz odrzucenia batcha z późniejszym retry. Pozostaje odtwarzanie zerwania na kolejnych etapach protokołu i restartu w trakcie aktywnego transferu/snapshotu.
- [ ] **Zmierzyć wydajność kolejki synchronizacji.** Lokalny GUI przyrostowo aktualizuje stan punktacji i tabelę dla nowego, chronologicznie najpóźniejszego QSO; pomiar tej ścieżki w logach około 2000 QSO nie zastępuje baseline'u dla synchronizacji sieciowej. Test integracyjny rejestruje pomiar lokalny dla dwóch operacji w jednym żądaniu (ok. 52 ms w bieżącym przebiegu). Zebrać czasy i liczbę żądań/błędów dla kolejek 1/8/16 oraz kontrolowanych opóźnień sieciowych, porównać z wysyłką pojedynczą i zmierzyć opóźnienie jednego QSO.
- [ ] **Dodać okresowy, nieblokujący audyt spójności.** Ręczny audyt jest dostępny. Automatyczne uruchamianie pozostaje odłożone do pomiaru kosztu na większych logach i weryfikacji zachowania w pilotażu; po nich można ustalić okres oraz warunek bezczynności.
- [ ] **Zmierz skalowanie limitu połączeń serwera.** Test sprawdza limit dwóch jednoczesnych klientów, odmowę nadmiarowego połączenia i zwolnienie miejsca po rozłączeniu. Nadal należy mierzyć rosnącą liczbę klientów i równoczesne synchronizacje, stabilność, czas zapisu, pamięć oraz zachowanie SQLite przy docelowej skali.
- [ ] **Przeprowadzić pilotaż zmian wydajnościowych i skali.** W docelowej LAN/VPN sprawdzić długą kolejkę, batchowanie, audyt spójności, kilka jednoczesnych klientów, utratę sieci i restart hosta. Potwierdzić zgodność QSO, brak utraty operacji i wyniki pomiarów przed zwiększeniem limitu lub uznaniem zmian za gotowe do zawodów.

### P3 — rozwój

- [ ] **Dokończyć odbiór niezależnego wyglądu okien.** Etapy I–VI, VIII i automatyczna część VII gotowe: 16 paneli, lokalne preferencje, kolory znaczeniowe, kontrast i wspólny edytor w Opcjach/menu kontekstowym. Testy obejmują niezależność A/B w SO1R/SO2V/SO2R, zmianę plików z otwartym edytorem, restart, resety, fonty 8/32 pt, CQ WW/IARU i około 2000 QSO, bez resetu modelu i zapisów SQLite podczas podglądu. Naprawiono szerokości dynamicznych nagłówków IARU i awarię resetu dokowania przy dużych fontach. Zestaw wyglądu: po 60 poprawnych wyników przy skali 100/150/200%, także 60 z AddressSanitizer (bez kontroli wycieków). Pełne UI w etapie VII: 138 poprawnych i sześć znanych wcześniejszych niepowodzeń. Integracja CMake, komplet 127 polskich tekstów modułu, dokumentacja i pomoc offline są gotowe. Pozostaje ręczny odbiór Windows/Linux (w tym rzeczywiste DPI, zmiana monitora, natywne dialogi i układy SO1R/SO2V/SO2R). Etap VII nie jest w całości zamknięty. Domyślne kolory i fonty pozostają bez zmian: [plan i macierz odbioru](docs/Plan_implementacji.md).
- [ ] **Rozwinąć odbiór emisji cyfrowych po sprawdzeniu integracji MMTTY.** Ocenić przenośny interfejs do dekoderów (np. FLdigi) oraz wiele okien RX, podświetlanie dupe/mnożników, przechwytywanie znaku i wymiany kliknięciem i kolejkę odebranych znaków. Przechwycenie ma wypełniać formularz, nigdy samodzielnie zatwierdzać QSO; zachować działanie bez dekodera i testować osobno integracje platformowe.
- [ ] **Rozwinąć integrację GTTY.** Uzgodnić interfejs zdarzeń z projektem GTTY, dodać obsługę nadawanej wymiany i odbieranego RST oraz bezpieczną koordynację TX dla pracy sieciowej/SO2R. Aktualną integrację opisuje [instrukcja](docs/Instrukcja_obslugi.md#gtty--rtty).
- [ ] **Uzupełnić bibliotekę profili zawodów według zweryfikowanego zapotrzebowania.** Zidentyfikować brakujące, często używane zawody, priorytetyzować je na podstawie potrzeb operatorów i dodać profile dopiero po weryfikacji aktualnych regulaminów, wymiany, punktacji, mnożników i eksportu
- [ ] **Uzupełnić polski katalog tłumaczeń.** Przetłumaczyć pozostałe komunikaty, okna dialogowe i podpowiedzi oraz dodać walidację pokrycia katalogu; nieprzetłumaczone teksty obecnie pozostają po angielsku.
- [ ] **Przeprowadzić pilotaż synchronizacji wielostacyjnej.** Przetestować kolejno dwie i trzy stacje, zmierzyć opóźnienia oraz zużycie zasobów, zweryfikować utratę sieci i restart hosta; przed szerszym wdrożeniem ustalić kryteria wydania i kontrolowany rollout.

## Zmiany wymagające sprzętu lub walidacji na stacji

### P2 — obsługa operatorska i niezawodność

- [ ] **Sprawdzić koordynację CW na rzeczywistej stacji wielonadajnikowej.** Zweryfikować zachowanie keyerów, czas rzeczywistego końca TX, utratę łączności i restart serwera przy odłączonym lub zabezpieczonym torze RF. Ocenić niezależny sprzętowy interlock; testy programowe nie gwarantują wyłączenia nadajnika.
- [ ] **Zweryfikować potwierdzanie CW przez Hamlib na sprzęcie.** Programowe testy obejmują fallback Dummy i abort/disconnect. Sprawdzić polling PTT, abort oraz rozłączenie na modelach używających ogólnego `wait_morse`; zweryfikować osobno niestandardowe callbacki.
- [ ] **Ocenić i dodać obsługę WinKeyer.** Wybrać model/protokół, sprawdzić wymagania transmisji szeregowej i dostępność sprzętu testowego, a następnie dodać provider z testami abortu, kolejki, rozłączenia i konfiguracji prędkości.
- [ ] **Zweryfikować CAT i pakowanie Hamlib na docelowych platformach.** Uruchomić skrypt pakowania Windows na Windowsie i sprawdzić fizyczne porty szeregowe, firmware oraz zachowanie po suspend/resume na wspieranych platformach.
- [ ] **Wykonać proof of concept integracji MMTTY na Windows.** MMTTY Engine udostępnia zdalne sterowanie przez komunikaty Win32, m.in. znaki RX/TX i sterowanie PTT/TX; nie jest to przenośny interfejs Qt ani API sieciowe. Najpierw zweryfikować z aktualnym MMTTY Engine 1.68a odbiór i kierunek znaków, uruchamianie/kończenie procesu, podtrzymanie komunikacji oraz współdzielenie zasobów audio/COM. Prototyp powinien przekazywać odebrany tekst do pól loggera bez automatycznego zatwierdzania QSO; nadawanie i dystrybucję SDK rozważyć dopiero po sprawdzeniu warunków licencji i testach sprzętowych. Szczegóły oraz źródła: [instrukcja użytkownika](docs/Instrukcja_obslugi.md#rtty-i-mmtty).

### P3 — rozwój i weryfikacja sprzętowa

- [ ] **Rozwinąć Advanced SO2R.** Istniejący kontroler OTRSP obsługuje podstawowy routing TX/RX, synchronizację pasma/emisji i mapowanie AUX; zweryfikować go sprzętowo, a następnie rozważyć konfigurowalne scenariusze dwóch radii oraz osobne klawiatury dla paneli. Zapewnić bezpieczne zachowanie przy utracie sterownika, zmianie fokusu lub błędzie routingu; nie przełączać torów ani nie nadawać bez jawnie skonfigurowanej ścieżki.
- [ ] **Dodać obsługę PTT, DVK i nagrywania audio.** Ustalić wspierane interfejsy i integrację z radiem lub zewnętrznym kontrolerem; zapewnić przerwanie transmisji i bezpieczne wyłączenie PTT przy błędzie, rozłączeniu lub zamknięciu aplikacji. Osobno ocenić nagrywanie RX/TX, audio stereo dla dwóch radii i ewentualne TCI.
- [ ] **Zweryfikować SO2V na sprzęcie.** Potwierdzić rzeczywisty tor RF/PTT, trasowanie TX/keyera oraz brak nadawania na niezamierzonym VFO. Przygotować macierz modeli: radio z dual-RX oraz radio z dwoma VFO bez jednoczesnego dual-RX.
- [ ] **Uzupełnić sprzętowe przełączanie SO2R.** OTRSP zapewnia podstawowe komendy TX/RX oraz konfigurowalne wartości AUX, ale nie steruje bezpośrednio PTT ani audio. Zweryfikować działanie AUX z docelowym osprzętem i osobno określić integrację przełączania PTT/audio, z bezpiecznym zachowaniem przy awarii lub utracie sterownika.
- [ ] **Zweryfikować SO2R na sprzęcie.** Sprawdzić dwa transceivery i porty CAT, przypisanie keyera, strojenie spotów, utratę połączenia A/B oraz brak przekierowania komend do drugiego radia.
- [ ] **Ocenić widmo radia jako źródło bandmapy.** Ustalić, czy warto dodać integrację ze źródłem widma (np. FlexRadio), wybrać wspierane API i urządzenia oraz sprawdzić obciążenie, opóźnienie i zachowanie po utracie połączenia.
- [ ] **Ocenić sterowanie rotatorem i obliczenia kierunku.** Ustalić wspierane kontrolery/protokoły, wymagane dane lokalizacyjne i zakres (ustawienie kierunku, obrót do stacji, krótka/długa ścieżka); przygotować testy symulacyjne, a sprzętową weryfikację przeprowadzić przed deklarowaniem obsługi.

## Wnioski z porównania loggerów

Szczegółowe porównanie DXLog/N1MM z bieżącą implementacją oraz finalna,
priorytetyzowana lista prac dla SO1R/SO2V znajdują się w
[analizie SO1R/SO2V](docs/Analiza_SO1R_SO2V.md). Zakres celowo nie obejmuje
Advanced SO2R ani pracy wielostacyjnej.
