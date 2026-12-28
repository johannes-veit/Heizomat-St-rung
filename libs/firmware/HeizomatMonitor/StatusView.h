#pragma once
#include <cstdint>

namespace hm {
// Read-only presentation logic: no change to the alarm or configuration.
enum class PanelState : uint8_t { Clear, Alarm, Suspect, Unarmed, Unavailable, Starting };
struct PanelInput {
 bool armed=false, alarm=false, qualifying=false, audioLive=false;
 bool servicesReady=false, restarting=false, configFault=false;
};
struct PanelView {
 const char* color;
 const char* title;
 const char* detail;
};
inline PanelState panelState(const PanelInput& p) {
 // Retained/confirmed alarms remain visible in case of configuration loss.
 if(p.alarm&&(p.armed||p.configFault)) return PanelState::Alarm;
 if(p.configFault)return PanelState::Unavailable;
 if(!p.armed) return PanelState::Unarmed;
 if(p.restarting) return PanelState::Starting;
 if(!p.audioLive || !p.servicesReady) return PanelState::Unavailable;
 if(p.qualifying) return PanelState::Suspect;
 return PanelState::Clear;
}
inline PanelView panelView(const PanelInput& p) {
 switch(panelState(p)) {
 case PanelState::Clear: return {"green","KEINE STÖRUNG","Kein bestätigter Heizomat-Störungston erkannt. Überwachung aktiv."};
 case PanelState::Alarm: return {"red","STÖRUNG",p.audioLive&&p.servicesReady&&!p.restarting?"Bestätigter Alarm aktiv. Anlage vor Ort prüfen.":"Bestätigter Alarm aktiv. Überwachung derzeit eingeschränkt."};
 case PanelState::Suspect: return {"amber","STÖRUNGSVERDACHT","Passende Tonimpulse erkannt. Alarmprüfung läuft."};
 case PanelState::Unarmed: return {"amber","ÜBERWACHUNG UNSCHARF","Keine automatische Störungsmeldung aktiv."};
 case PanelState::Starting: return {"amber","NEUSTART","Überwachung startet neu."};
 default: return {"amber","ÜBERWACHUNG EINGESCHRÄNKT","Audio, Verbindung oder Meldefunktion nicht bereit. Diagnose prüfen."};
 }
}
}
