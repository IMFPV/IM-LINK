#include "spout.h"
#undef WIN32_LEAN_AND_MEAN               // lo ridefinisce Spout
#include "SpoutDX.h"

bool Spout::apri(ID3D11Device *dev) {
    chiudi();
    auto *s = new spoutDX;
    if (!s->OpenDirectX11(dev)) { delete s; return false; }
    sx_ = s;
    return true;
}

void Spout::chiudi() {
    if (!sx_) return;
    auto *s = static_cast<spoutDX *>(sx_);
    s->ReleaseSender();
    s->CloseDirectX11();
    delete s;
    sx_ = nullptr;
    inviato_ = fallito_ = false;
}

void Spout::invia(ID3D11Texture2D *t) {
    if (!sx_ || !t) return;
    if (fallito_ && GetTickCount64() < riprova_) return;
    auto *s = static_cast<spoutDX *>(sx_);
    if (!inviato_) s->SetSenderName("Goggles");   // ReleaseSender cancella il nome
    inviato_ = s->SendTexture(t);
    fallito_ = !inviato_;
    if (fallito_) { riprova_ = GetTickCount64() + 2000; s->ReleaseSender(); }
}

void Spout::ferma() {
    fallito_ = false;
    if (!sx_ || !inviato_) return;
    static_cast<spoutDX *>(sx_)->ReleaseSender();   // sparisce dall'elenco di OBS
    inviato_ = false;
}
