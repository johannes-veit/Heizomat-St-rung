# JVHeizomat – Akustischer Störmelder

M5Stack AtomS3U (K125, ESP32-S3, 8 MiB Flash) und IP-Symcon 9.0. Firmware **0.2.5-RC8**, Symcon-Modul 0.2 Build 10. Release-Kandidat; echte Installation und Push-Empfang müssen vor Ort geprüft werden. Der Melder ist zusätzliche Störungsinformation, keine Heizungssteuerung oder Sicherheitseinrichtung.

## RC8: Prozesssicherheitsprüfung

- Audioerfassung und gespeicherter Zustand werden vor der WLAN-Initialisierung gestartet. Ein passender Watchdog-/Software-Neustart während einer WLAN- oder Weboperation löst beim folgenden Boot eine RTC-basierte Dienstpause aus (WLAN 600 s, Webserver 120 s). Normale Kaltstarts/absichtliche Neustarts bleiben ohne diese Pause. RTC-Speicher ist kein dauerhafter Stromausfallspeicher; echte Hardware-Tests erforderlich.
- Fehlende Task-Allokationen werden alle 30 s erneut versucht, ohne eine laufende Audioauswertung allein wegen fehlendem LED-/Netzwerk-/Supervisor-Task neu zu starten. Wenn die Audio-Ereignisqueue nicht verfügbar ist, bleiben letzte Alarm-/Fehlerzustände als atomare Fallback-Information sichtbar, Verluste werden gezählt. Der vorhandene 30-s-Audio-Hänger-Watchdog bleibt erhalten.
- LED-Aufgabe ist von der Hauptschleife getrennt und verwendet einen zeitbegrenzten RMT-Transfer auf GPIO35. Bei länger als 5 s stale Haupttask-Heartbeat wird kein Grün gehalten; bestätigte Alarme behalten Vorrang. RMT-Funktion/Mikrofon und LED-Farben physisch prüfen.
- Vor/ nach lokalen HTTP-Aufrufen werden Alarmereignisse verarbeitet. Bei neuer Alarmqualifikation, Audio-/Speicherfehler oder fehlerhaftem OTA-Chunk Upload abbrechen. Die Version gilt im OTA-Healthcheck erst als bereit, wenn bei konfiguriertem Symcon eine frische signierte Bestätigung vorliegt.
- Beschädigte/fehlende Gerätekonfiguration neben bereits gespeicherten Zuständen führt nicht zu Löschung/Überschreiben der bestehenden Alarmwarteschlange; keine stillschweigende neue Inbetriebnahme. Gespeicherte Konfigurations-/Journal-/Queue-Layouts, Symcon-Schlüssel, Pushover, Ton-/Alarmparameter, feste IP und Partitionen unverändert.
- Abgeschnittene oder konstante Audioframes gelten als fehlerhafte Eingangsdaten; auch starke Sättigung (mindestens 10 % Samples nahe den Wandlergrenzen) darf nicht als gültige Ruhe ausgelegt werden. Alarmparameter bleiben unverändert.
- Hosttests: `tests/rc8_process_safety_test.cpp` zusätzlich zu den RC7-WLAN-/LED-Tests; alle mit C++17, -Wall -Wextra -Werror bestanden. App-Build mit ESP32-Core 3.3.7 bestanden, 1.215.648-Byte-App, Partitionsimage bytegleich. Die Sicherheitsfunktionen sind keine zertifizierte Sicherheitssteuerung. Reale Unterbrechungstests und Meldeprüfung vor Einsatz erforderlich.

## RC7: WLAN-Wiederanlauf, feste LAN-IP, Status-LED und Watchdog

- Firmware 0.2.5-RC7: Konfigurations-/Journal-/Warteschlangenformat, OTA-Slots und signiertes Symcon-Protokoll bleiben unverändert. Kein neuer Kopplungscode. Der Symcon-Modul-Build 10 bleibt unverändert.
- WLAN: erster Versuch nach Boot, sofort nach Verbindungsverlust, Wiederholung alle 30 s; nach jeweils 120 s ohne nutzbare IPv4-Verbindung Funkmodul aus-/einschalten (1 s Pause). Kein Geräte-Neustart nur wegen WLAN-Ausfall; Audiotask bleibt aktiv. Kein Funkreset während OTA/Versand. Geschütztes Setup-WLAN wie bisher nach 60 s; bei Funkreset für die verbleibende Sitzungszeit wiederhergestellt. Webserver wird neu gebunden.
- Scheinbar verbundener Funk: nach mindestens drei negativen Transportergebnissen über mindestens 180 s oder fünf Minuten ohne gültige Uhrzeit ist ein begrenzter zusätzlicher Funkreset möglich (höchstens alle 15 min). Eine HTTP-Antwort beendet die Transportfehlerqualifikation. Keine Behauptung, dass ein Cloud-/Router-Ausfall damit behoben werden kann.
- ESP32-Hardware-Task-Watchdog (90 s, Haupttask und Idle-Tasks) wird bereits vor WLAN/NVS eingerichtet. Unabhängiger Haupttask-Watchdog 90 s, Audio-Watchdog 30 s und Netzwerk-Task-Grenze 60 s samt 15-minütiger Kanalquarantäne bleiben bestehen. Diagnose meldet Watchdog-Status und Funkreparaturen.
- IP: zunächst weiterhin DHCP. Dieselbe aktuell zugewiesene IP im DHCP-Server für die Stations-MAC reservieren; anschließend in der Weboberfläche unter **Feste LAN-IP** die Reservierung bestätigen und die aktuelle LAN-IP dauerhaft festlegen. Netzmaske, Gateway und DNS werden übernommen. Separate NVS-ID netcfg, an SSID gebunden; aktiv ab Kaltstart/Funkreset. DHCP-Rückkehr über denselben Abschnitt und Neustart möglich. Keine erzwungene fremde Adresse und keine persönlichen Netzwerte im Repository.
- RGB-LED (K125, GPIO35, GRB): Grün = normal; Gelb = Verbindung fehlt/Start/Update; Rot pulsierend = bestätigter Heizomat-Alarm; Rot/Gelb im Wechsel = Alarm plus Verbindungsfehler; technischer Fehler rot blinkend; Blau = unscharf; Gelb pulsierend = laufende Alarmqualifikation. Farbe/Helligkeit und Kaltstart auf Hardware verifizieren.
- App-OTA über die vorhandene Weboberfläche, keine Vollflash-/Bootloader-Datei. Hardware-Test Stromausfall, verspätetes WLAN, DHCP-Ausfall mit gespeicherter statischer IP, Alarm, Push und signiertes Lebenszeichen erforderlich.
- Hosttests: `g++ -std=c++17 -Wall -Wextra -Werror -I libs/firmware/HeizomatMonitor tests/rc7_wifi_recovery_test.cpp -o /tmp/wifi_test && /tmp/wifi_test`; analog `tests/rc7_led_status_test.cpp`.

## RC4: Symcon Connect TLS

Separater Connect-Truststore mit USERTrust RSA/ECC sowie Sectigo R46/E46 aus dem öffentlichen Mozilla-Systemtruststore. Pushover-Truststore unverändert. TLS-Fehlercode im Diagnosebericht und verlängerte Connect-Handshake-Frist; HTTPS-Zertifikats- und HMAC-Prüfung bleiben verpflichtend. Keine Konfigurations-/NVS-Änderung; OTA-App für vorhandenes RC3. Die konkrete Live-Verbindung ist nach dem Update zu prüfen.

## Build 10: gezielte HTTP-403-Diagnose

Lokal getrennte Ablehnungsgründe für Empfangsschlüssel, JSON-Envelope, HMAC, signiertes Schema und Uhrzeit. Bei gültiger HMAC-Signatur zeigt eine abgelehnte Uhrzeit auch die Zeitabweichung an. HTTP-Antwort bleibt generisch; keine Schlüssel, Signaturen oder Payloads werden protokolliert. `JVH_GetReceiveDiagnostic(InstanzID)` liefert den aktuellen, bereinigten Empfangsstatus und den Offline-Push-Status ohne Änderungen an der Konfiguration. RC6 bleibt unverändert.

## Build 9 / RC6: ereignisgesteuerte Überwachung mit wenig Polling

- Regulärer Symcon-Watchdog nur alle 300 s. Ein frisches signiertes Lebenszeichen setzt eine lokale 65-s-Frist zurück; nur bei fehlendem Empfang folgen lokale Prüfungen im 60-s-Abstand. Fünf echte getrennte Beobachtungen und mindestens 300 s bleiben erforderlich. Kein zusätzlicher Netzwerk-Ping. Normale bestätigte Lebenszeichen bleiben bei 60 s, damit die fünfminütige Ausfallgrenze sinnvoll bleibt.
- Echte Zustandsänderungen, Wiederverbindung und fällige Pushs lösen eine lokale einmalige Verarbeitung aus (ca. 1 s); die fünfminütige Grundprüfung verzögert daher keinen bestätigten Alarm um weitere fünf Minuten. Bei Ausfall bleiben die 60-s-Nachprüfungen aktiv.
- UI-Aktualisierung und Push-Zielauflösung außerhalb der Empfangssperre; separate Sperre für Anzeige. Historische Alarmzeit bei NTP-Rückkorrektur verhindert keinen neuen gültigen Empfang; Signatur, Zeitfenster und Replay-Schutz unverändert. Separate 60-s-Wartefrist pro Push-Art verhindert wechselseitiges Umgehen der Wiederholgrenze.
- RC6: Aktueller Erstalarm bleibt vorrangig; ältere gespeicherte Alarmmeldungen können überfällige Symcon-Lebenszeichen nicht mehr dauerhaft blockieren. Gleiche Konfigurations- und Partitionslayouts, OTA kompatibel.

## Build 8 / RC5: gemeinsame Zustandslogik und Wiederanlauf

- Ein bestätigter Offline-Zustand bleibt für Anzeige, Online-Variable und Push identisch, bis ein neuer authentifizierter Empfang die Episode beendet. Watchdog-Verzögerungen nach der Bestätigung und das Ende einer Ruhezeit können die Push-Berechtigung nicht mehr auseinanderlaufen lassen. Vor Bestätigung weiterhin mindestens 300 s und fünf getrennte Prüfungen; verzögerte Prüfungen bis 300 s Abstand werden berücksichtigt, nicht als fiktive Mehrfachprüfungen gezählt.
- Schneller WebHook-ACK ohne Visualisierungs-/Empfängersuche; Kachel aus persistiertem Zustand beim nächsten 10-s-Watchdog aktualisiert. Gültiger POST repariert veralteten Bereitschaftsmarker. Ein fehlerhafter lokaler Bereitschaftsmarker alleine erzeugt bei bestehendem Empfang kein Gelb; ein unlesbarer Empfangszustand wird als technische Störung rot angezeigt. Begrenzter Registrierungsversuch bei fehlendem Empfang; fremde Hooks bleiben geschützt.
- Diagnose: letzter WebHook (auch Ablehnung), Watchdog-Zeit und maximaler Abstand, letzter angenommener Push und letzter Versandversuch (auch fehlendes Ziel/Fehler). Signaturschutz und 180-s-Fenster unverändert; großer nachweisbarer lokaler Zeitrücksprung kann alten Zeitstempel-Wasserstand berichtigen, Boot-/Sequenzschutz bleibt.
- Stack RC5: fällige Lebenszeichen bekommen bei Pushover-Rückstau einen begrenzten Slot, Erstalarm weiter vorrangig; kein dauerhaftes Zurückhalten durch schwankende Tonqualifikation. Bei HTTP 403/409 schnellere erneute Zustandsaufnahme und begrenzte NTP-Neusynchronisierung, explizites Retry-After bleibt erhalten. Abgelaufene Symcon-Quarantäne wird gelöscht; 15-min-Schutz nach echtem TLS-Hänger bleibt, um akustische Überwachung vor Neustartschleifen zu schützen. Diagnose zeigt Versuche, signierte Bestätigungen, Wartezeit und Quarantäne. NVS- und Partitionierungsformat unverändert.
- Installation: zuerst Symcon Build 8 aktualisieren. RC5 ist mit dem bisherigen signierten Protokoll kompatibel, separat per OTA-App-BIN installierbar. Keine neue Kopplung erforderlich; Hardware-/Connect-Livetest bleibt notwendig.

## Symcon Build 7: robuste Mehrfachprüfung

- Mindestens 300 s ohne neues authentifiziertes Lebenszeichen UND fünf getrennte watchdog-Beobachtungen im Abstand von mindestens 60 s (maximal 100 s zwischen Beobachtungen). Bei normalem Watchdog ab etwa fünf Minuten, abhängig von Toleranz und Beobachtungszeitpunkt. Ein einziges spätes Prüfen, wiederholte Ticks derselben Sekunde oder ein Zeitsprung reichen nicht. Die eingestellte längere Frist bleibt erhalten. Keine direkte Pingprüfung des Stacks über fremde VLANs.
- Jeder neue, gültige und nicht wiederholte signierte Empfang löscht die gesamte Ausfallqualifikation und einen offenen Offline-Push. Ein bestätigter Ausfall bleibt bis zur Wiederkehr in der Kachel sichtbar. Pro zusammenhängendem Ausfall höchstens ein angenommener Offline-Push.
- Technische Warnungen (Mikrofon, Scharfschaltung, Speicher, Pushover, Journal) erst bei mindestens fünf Minuten derselben, anhand frischer signierter Zustände bestätigten Beeinträchtigung. Historische Zählerrücksetzung allein erzeugt keine dauerhafte Warnung.
- Echte vom Stack bestätigte Alarme sofort bei frischem Zustand; Wiederholungen nur bei weiterhin frischem Alarmzustand. Bereits behobene Ereignisse bleiben diagnostisch sichtbar, lösen aber keinen nachträglichen Symcon-Push aus.
- Neue Diagnosevariable „Letzter automatischer Push“ mit Art, Zeitpunkt und Begründung; „Lebenszeichen und Ruhezeit“ zeigt Prüfzähler, Lücke und technische Qualifikation. Ruhezeit bleibt erhalten. Firmware RC4 und Pushover auf dem Stack unverändert.
- CI prüft die exakten Grenzfälle, 24 Stunden lückenhafter Lebenszeichen (60–290 s), schnellen Mehrfachaufruf, Zeitkorrekturen, Wiederkehr während Versandvorbereitung, technische Transienten, echte Alarme und Ruhezeit. Kein direkter Feldtest auf der SymBox.

## Symcon Build 6: Offline-Toleranz und tägliche Push-Ruhezeit

- Bestehende Instanzen im Modul-Control aktualisieren, nicht löschen. Firmware RC4, Kopplung, Push-Ziel und eingestellte Offline-Frist bleiben erhalten. Neue Instanzen: 300 s.
- Ruhezeit standardmäßig aktiv, 04:45–05:30 Uhr, frei einstellbar (HH:MM, Europe/Berlin, auch über Mitternacht). Ungültige oder gleiche Zeiten deaktivieren die Sperre; man kann sie auch per Checkbox abschalten.
- Während der Ruhezeit werden keine automatischen Symcon-Push-Aufträge erteilt, auch nicht bei Heizomat-Alarm. Kachel und Empfang bleiben aktiv; Pushover und manuell angeforderter Symcon-Test-Push sind unabhängig. Nach Ende werden weiterhin relevante fällige Meldungen weitergeführt; bereits beendete Störungen werden nach der Ruhezeit nicht nachträglich als Push gemeldet. Offene Nachmeldungen werden während der Ruhezeit verworfen; Ereigniszähler und letzter Alarm bleiben als Diagnose erhalten.
- Offline erst nach ununterbrochener, einstellbarer Empfangslücke; frische signierte Sequenz widerruft offene Offline-Meldung. Vor Absendung wird nochmals geprüft; bereits von Symcon angenommene Push-Aufträge können nicht zurückgerufen werden.
- Versteckte Diagnosevariable „Lebenszeichen und Ruhezeit“ zeigt letzte Empfangszeit, letzte Empfangslücke ab 90 s, größte Lücke und Ruhezeitstatus. Bei Neustart des monotonen Zeitgebers oder Migration wird einmalig eine volle Beobachtungsfrist eingeräumt. Die konkrete Ursache des täglichen Ausfalls kann nur mit echten Empfangsdaten bestimmt werden.

## Installation in IP-Symcon

1. Im Modul-Control die GitHub-Adresse `https://github.com/johannes-veit/Heizomat-St-rung` (Branch `main`) hinzufügen.
2. Instanz **JVHeizomat** anlegen. Der native Empfänger registriert `/hook/jvheizomat` und erzeugt automatisch einen individuellen Schlüssel in einem internen Attribut. Bestehende fremde WebHooks werden nicht überschrieben; nur eine Instanz betreiben. Der Watchdog prüft die WebHook-Konfiguration alle 30 s und registriert bei Verlust der Bereitschaft bzw. Wechsel der WebHook-Control-Instanz erneut.
3. Push-Ziel auf Automatisch belassen. Das Modul bevorzugt die aktive Push-Kachelvisualisierung des bestehenden LCN-Alarmanlagen-Moduls (falls eindeutig), sonst eine eindeutig vorhandene Kachelvisualisierung. Nur bei Mehrdeutigkeit oder ungültiger manueller Auswahl ist eine Auswahl nötig. Test-Push auslösen und Handyempfang prüfen. Symcon sendet an die registrierten Geräte der gewählten Visualisierung.
4. **Kopplungscode anzeigen**. Der Code enthält die aus Symcon Connect abgeleitete HTTPS-Adresse und den geheimen HMAC-Schlüssel. Nicht veröffentlichen. Im lokalen Webinterface der Firmware ab 0.2.5-RC3 unter „IP-Symcon Connect“ in das Passwortfeld „Kopplungscode aus JVHeizomat“ einfügen und speichern. Die Verbindung wird automatisch aktiviert. Alternativ sind URL und Schlüssel einzeln konfigurierbar.
5. Die Variable **Heizomat** in die gewünschte Visualisierung übernehmen. Keine Diagnosevariablen verlinken; diese sind standardmäßig ausgeblendet und im Objektbaum verfügbar (versteckte Objekte einblenden).

| Anzeige | Bedingung |
| --- | --- |
| Keine Störung – Pastellgrün, statisch | Gültige Lebenszeichen, keine bestätigte Störung, Überwachung intakt |
| Störung – sanft pastellrot pulsierend | Bestätigter Alarm oder technische Überwachungsstörung einschließlich fehlendem/fehlgeschlagenem Symcon-Push, Verbindung besteht |
| Verbindung unterbrochen – Pastellgelb, statisch | Noch nicht verbunden, Empfänger nicht aktiv oder letztes gültiges Lebenszeichen mindestens 300 s ohne neuen gültigen Empfang (einstellbar) |

Bei gleichzeitigem Kommunikationsausfall zeigt die Kachel gelb; letzter Alarmzustand und Alarm-Push-Folge bleiben erhalten. Die Kachel enthält ausschließlich den jeweiligen Text, ohne weitere Werte oder Schaltflächen. Originalfarbtöne aus JVGaragentor/JVSchiebetor: Grün #9de1ba, statisches Gelb #f3d893, Rot #f9d5d0 bis #ec9992 mit 1,6-s-Puls und schwarzer Schrift. Reduzierte Animationen werden gemäß Betriebssystem-/Browser-Einstellung berücksichtigt.

## Datenweg und Alarm

Stack → ausgehendes HTTPS → Symcon Connect → WebHook auf SymBox. Keine direkte VLAN-Verbindung, kein Portforwarding. Eigenständiges Pushover bleibt erhalten; ein festhängender Netzwerkkanal wird nach dem kontrollierten Neustart separat bis zu 15 Minuten pausiert, um wiederholte Neustarts und Verlust der Zeitqualifikation zu vermeiden. Echte Alarme haben Vorrang vor Testmeldungen. Ein dauerhaft als fehlerhaft gemeldetes Journal wird nach technischer Qualifikation als Überwachungsstörung angezeigt; Symcon verwendet separat die automatisch ermittelte oder explizit gewählte Kachelvisualisierung. HTTPS nur mit gültigem Zertifikat, HMAC-SHA256 authentifiziert, mit signierter Empfangsbestätigung, Sequenz und Zeitfenster. Standard-Lebenszeichen alle 60 s; bei Statusänderung zeitnah, standardmäßig nach mindestens 300 s ohne gültigen neuen Empfang und fünf getrennten Prüfungen offline. Wiederholte Telegramme verlängern Online-Status nicht. Neue authentifizierte Telegramme innerhalb des unveränderten 180-s-Signaturzeitfensters setzen den Empfangstimer ab tatsächlichem Eingang zurück. Ein monotoner Zeitgeber schützt die Offline-Erkennung vor Uhrzeitkorrekturen. Ein langsamer Push hält keine Empfangssperre; Empfängerwechsel, neue Störungs-/Offline-Episoden und Uhrzeitkorrekturen werden separat geprüft. Das Ergebnis wird nur dem reservierten Ereignis zugeordnet. Bestätigte, vor dem Erst-Push beendete Alarme bleiben in den Diagnosezählern; es wird kein nachträglicher Push gesendet.

Standardmäßig 5 Minuten wiederkehrendes passendes Piepen zur ersten Meldung. Zwei weitere Meldungen im Abstand von 5 Minuten, Meldung 4–10 alle 30 Minuten, ab Meldung 11 unbegrenzt alle 60 Minuten bis zum Alarmende. Symcon übernimmt den bereits bestätigten Alarm direkt. Ein lokal gespeicherter Ereigniszähler ermöglicht begrenzte Nachmeldung; keine garantierte Handy-Zustellung.

## Firmware

Gemeinsamer Quellstand: `libs/firmware/HeizomatMonitor/`. Keine persönlichen WLAN-Daten, Schlüssel, IP-Adressen oder individuell gebundenen Installer in Git. Ein personenbezogener USB-Installer wird separat ausgeliefert. Er prüft alte App, Partitionen und Zielgerät und legt vor dem Flashen eine verifizierte App0-Sicherung an, ohne NVS auszulesen. Keine automatische Rückstufung. Die Firmware kann nach dem Erstupdate im vertrauenswürdigen lokalen WLAN über die integrierte Oberfläche per OTA aktualisiert werden (nur App-BIN; kein merged/bootloader/partitions-Image). Bootloader und Partitionslayout bleiben unverändert. Keine automatische Fernaktualisierung und kein garantiertes Rollback bei nicht startender Firmware.

Reproduzierbarer Build mit Arduino CLI 1.6.1, ESP32 Core 3.3.7:

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.7 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli compile --fqbn 'esp32:esp32:esp32s3:FlashSize=8M,PartitionScheme=default_8MB,USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=disabled,FlashMode=qio' --output-dir out libs/firmware/HeizomatMonitor
```

Der lokale RC2-Build benötigt 1.178.421 Bytes Programm-Speicher (35 % eines 3.342.336-Byte-OTA-Slots), 50.212 Bytes statischen RAM. Die 8-MiB-Partitionstabelle blieb unverändert. Die App-BIN enthält 1.178.576 Bytes.

## Tests

`tests/`: C++ Host- und Langzeitsimulationen, Browser-Status-/OTA-Tests, PHP-Protokoll-, Kachel- und Modul-Lebenszyklus-Tests mit SDK-Testdouble. Der Firmware-Build, C++- und Browser-Tests wurden lokal ausgeführt. PHP-/Symcon-Laufzeit und die tatsächliche Kommunikation mit Hardware und Mobilgeräten müssen separat geprüft werden. Der CI-Workflow prüft den öffentlichen Quellstand; er flasht kein Gerät automatisch.

Dokumentation: [Symcon WebHook SDK](https://www.symcon.de/de/service/dokumentation/entwicklerbereich/sdk-tools/sdk-php/module/registerhook/), [Webinhalt](https://www.symcon.de/de/service/dokumentation/entwicklerbereich/sdk-tools/sdk-php/darstellungen/webinhalt/).
