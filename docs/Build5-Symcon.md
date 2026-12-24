# Symcon-Modul 0.2 Build 5
- Native Push-Benachrichtigungen der Kachelvisualisierung (VISU_PostNotificationEx).
- Standardwert PushTarget=0 bedeutet automatische Aufloesung, kein manuelles WebFront.
- Vorhandene eindeutige aktive Push-Konfiguration der LCN-Alarmanlage wird nur gelesen und bevorzugt. Ohne eine solche Konfiguration wird eine einzige vorhandene VISU-Instanz verwendet. Mehrdeutigkeit oder geloeschte explizite Auswahl werden nicht durch Versand an beliebige Empfaenger umgangen.
- Symcon sendet an die registrierten Mobilgeraete der gewaehlten Visualisierung. Kein automatischer Versand an weitere Visualisierungen; der reale Smartphone-Empfang ist einmalig zu testen.
- Ein Wechsel des automatisch ermittelten Ziels waehrend eines Push-Auftrags darf den noch offenen Alarm fuer das neue Ziel nicht verbrauchen.
- Keine Aenderung an Firmware, Kopplungsschluessel, WebHook, Alarmzeit, Wiederholung, Kachelfarben oder Pushover.
- Ohne bereits verlinkte Heizomat-Kachel kann ein Push-Auftrag angenommen werden (TargetID 0, kein direkter Navigationssprung).
