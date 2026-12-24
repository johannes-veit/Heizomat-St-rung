# RC3 – Härtung vor Erstinstallation
24.12.2026

## Festgestellte und behobene Schwachstellen

- Ein Netzwerk-Worker, der bei Pushover >60 s hängt, konnte die Firmware in wiederholte Neustarts treiben. Separater persistenter Pushover-Quarantänemarker (max. 15 min, auch vor NTP), unabhängig vom bisherigen Symcon-Marker. Der zweite Kanal kann weiterarbeiten, sobald der Worker wieder gestartet ist. Eine Störung der gemeinsamen Stromversorgung/WLAN-Verbindung bleibt beiden Kanälen gemeinsam.
- Gewöhnliche Test- oder Mikrofonmeldungen konnten einen aktuellen bestätigten Alarm verzögern. Aktuelle Erstmeldungen werden vorgezogen, ohne den in-flight Queue-Kopf zu ändern; Retry-After und API-Fehlerbremse bleiben gültig.
- Verzögerte signierte Frames konnten noch einen ganzen Heartbeat-Timeout ab Empfang gewähren. Gültigkeit zählt nun ab dem früheren authentifizierten Frame-Zeitpunkt bzw. Empfang; Duplikate verlängern weiterhin nicht.
- WFC-Aufruf konnte unter Empfangs-Semaphor blockieren. Separater Push-Semaphor und persistierte Reservierung: Eingänge können aktualisieren, ein alter Push-Abschluss kann keinen neueren Alarm als versandt markieren.
- Bestätigte kurze Alarme vor erfolgreichem Symcon-Erst-Push wurden unter Umständen nicht nachgemeldet. Nicht bestätigte Erst-Pushs werden als nachzumeldende Ereignisse behalten; bei Kommunikationsfehlern sind Doppelmeldungen im Zweifel möglich, keine garantierte Zustellung.
- Hook-Registrierung bei noch nicht verfügbarem WebHook Control: automatischer Wiederholversuch alle 30 s bei inaktiver Registrierung, keine Übernahme fremder Pfade. Diagnosevariablen nur bei Wertänderung schreiben.
- Temporäres Setup-WLAN konnte bei längerem Ausfall wieder sofort aufspringen. Nur einmal je WLAN-Ausfall; physische Taste bzw. authentifizierter Einrichtungsbefehl erlauben erneutes Aktivieren.
- Mikrofon-Reinitialisierung mit fehlgeschlagenem Abbau führt über den Haupttask mit Persistenzversuch zum Neustart; Journalfehler bleiben nach Neustart sichtbar, sofern Flash/NVS noch beschreibbar ist.
- USB-App-Backup vor der ersten Änderung, MAC/Flash/Partitionen geprüft, keine NVS-Lesung oder -Schreiben. Backup ist kein automatisches Downgrade. WLAN-OTA bleibt wie bisher auf inaktive App-Partition begrenzt.

## Unverändert

Akustische Parameter und NVS-ABI: DeviceConfig 256 B, Outbox 220 B, Symcon-Konfiguration 264 B, Journal 12 B. Neue selten geschriebene separate NVS-Marker, kein neues Partitionslayout. Alarm ab fünf Minuten (einstellbar); Pushs 2/3 nach weiteren je 5 min, 4–10 nach je 30 min, ab 11 unbegrenzt stündlich, nach jeweiliger API-Annahme. Visu: grün/rot pulsierend/gelb, keine zusätzlichen Inhalte.

## Prüfgrenzen

Lokaler Firmware-Build, C++-Hostsimulationen inkl. UBSan für die Regressionen, Browser-Tests und Originalton-Test. PHP-Tests und SDK-Mock im CI. Keine reale Messung des Heap-Verhaltens bei TLS/OTA in einem AtomS3U, kein tatsächliches Flashen via Windows, keine Ausführung der Modul-API auf einer echten SymBox und kein realer Ende-zu-Ende-Push. Der Live-Abnahmetest ist zwingend. Insbesondere kann die Zusatzüberwachung bei Strom-/Netzausfall nicht die Sicherheitskette des Heizomaten ersetzen.
