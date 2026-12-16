// Chiave della diretta nel Gestione credenziali di Windows (come il Portachiavi su IM-LINK Mac):
// mai nei file, nelle impostazioni o nei messaggi. Una per servizio ("IM-LINK Win live/YouTube").
#pragma once
#include <string>

namespace chiavi {
std::string leggi(const std::wstring &servizio);                 // UTF-8; vuota se non c'è
bool scrivi(const std::wstring &servizio, const std::string &v);   // v vuota = cancella
}
