# Symcon-Modul 0.2 Build 4
Firmware unverändert 0.2.5-RC3. Kein erneutes Flashen notwendig.

## Visualisierung
Exakte Tor-Palette aus JVGaragentor/JVSchiebetor: Grün #9de1ba, statisches Gelb #f3d893, roter Puls #f9d5d0 bis #ec9992 (1,6 s, sanfter Schatten), Text #080808, Ecken 6 px. Bei reduzierter Bewegung statisches Rot #efaaa7. Keine zusätzlichen Texte, Symbole, Zahlen oder Bedienelemente in der Kachel.

## Prozesssicherheit
- WebHook-Besitz und Control-Instanz alle 30 s erneut prüfen; keine fremden Hooks überschreiben. Empfängerregistrierung bei fehlender Bereitschaft oder geänderter Control-Instanz. Native, flüchtige Hooks können in der persistenten Eigenschaft nicht sichtbar sein; ein fehlendes Lebenszeichen wird unabhängig davon nach dem konfigurierten Timeout gelb.
- Push-Ziel anhand tatsächlicher WebFront-Instanz prüfen, auch wenn sie gelöscht oder gewechselt wurde. Keine teure Vollauflistung aller Instanzen bei jedem Lebenszeichen. Fehlende Konfiguration oder explizit fehlgeschlagener Push bleibt bei bestehender Verbindung rot; Diagnoseeigenschaft separat. Erfolgreicher Test-Push kann die lokale Fehlermeldung zurücksetzen. API-Annahme beweist nicht Handy-Zustellung.
- Wenn der Empfänger beim Versand gewechselt wird, verbraucht eine alte Bestätigung nicht den Alarm des neuen Empfängers. Beendete und neu begonnene Offline-/Überwachungsstörungen werden getrennt gezählt. Bei unbekanntem Ausgang sind Doppelmeldungen im Zweifel möglich; keine garantierte Zustellung.
- Authentifizierte, streng aufsteigende Sequenz innerhalb desselben Boots darf nach kleiner NTP-Korrektur verarbeitet werden; Zeitfenster und Replay-Barriere für andere Boot-IDs bleiben bestehen. Große Rücksprünge begrenzen zukünftige Wartezeiten eines bereits gespeicherten Pushs.
- Neuer Zustandsfehler-Latch: beschädigte bzw. nicht sicher gespeicherte Zustände führen zu Gelb; ein authentifizierter gültiger und verifizierter Snapshot kann einen vorübergehenden Persistenzfehler beheben. Die letzten Alarmdaten werden nicht automatisch gelöscht. Build 3 Zustand und Kopplungsschlüssel bleiben erhalten; zwei neue Felder werden rückwärtskompatibel ergänzt.
- Die drei Anzeigen bleiben unverändert in ihrer Bedeutung. Gelb hat Vorrang, wenn der Datenweg nicht verfügbar ist; ein vorheriger Alarm bleibt in Diagnose/Push-Logik erhalten.

## Prüfung und Grenzen
PHP-Tests für Palette, HMAC/Replays, Uhrzeitkorrektur, Push-Reservierung, Offline-/Fault-Episoden, Empfängerwechsel, lokale Push-Fault-Anzeige, Datenmigration, Hook-Konflikt und Wiederanlauf. SDK-Testdouble ersetzt keine echte IP-Symcon-Instanz. Die reale SymBox, der M5Stack und beide Smartphones wurden hier nicht verbunden; der Live-Abnahmetest bleibt erforderlich. Die Firmware- und USB-Updatepakete bleiben unverändert.
