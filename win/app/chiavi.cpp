#include "chiavi.h"
#include <windows.h>
#include <wincred.h>

namespace {
std::wstring nome(const std::wstring &servizio) { return L"IM-LINK Win live/" + servizio; }
}

std::string chiavi::leggi(const std::wstring &servizio) {
    PCREDENTIALW c = nullptr;
    if (!CredReadW(nome(servizio).c_str(), CRED_TYPE_GENERIC, 0, &c)) return {};
    std::string v(reinterpret_cast<const char *>(c->CredentialBlob), c->CredentialBlobSize);
    SecureZeroMemory(c->CredentialBlob, c->CredentialBlobSize);
    CredFree(c);
    return v;
}

bool chiavi::scrivi(const std::wstring &servizio, const std::string &v) {
    const std::wstring n = nome(servizio);
    if (v.empty()) return CredDeleteW(n.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    CREDENTIALW c = {};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = const_cast<LPWSTR>(n.c_str());
    c.CredentialBlobSize = DWORD(v.size());
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(v.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.UserName = const_cast<LPWSTR>(L"stream key");
    return CredWriteW(&c, 0) != FALSE;
}
