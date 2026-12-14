// Impostazioni dell'uscita (OBS, registrazione, replay). Salvate tra un avvio e l'altro.
// Il video nella finestra per il pilota resta sempre quello grezzo, salvo "mostra l'uscita".
import Foundation

enum Stabilizzazione: Int { case spenta = 0, subito = 1, morbida = 2 }
enum Formato: Int, CaseIterable {
    case f4x3 = 0, f16x9 = 1, f9x16 = 2, f1x1 = 3
    var dimensioni: (Int, Int) {
        switch self {
        case .f4x3: return (1440, 1080)
        case .f16x9: return (1920, 1080)
        case .f9x16: return (1080, 1920)
        case .f1x1: return (1080, 1080)
        }
    }
    var nome: String { ["4:3 (original)", "16:9 (YouTube)", "9:16 (Reels, vertical)", "1:1 (square)"][rawValue] }
}
enum CosaRegistrare: Int { case uscita = 0, originale = 1, entrambi = 2, finestra = 3 }

struct Impostazioni {
    var stabilizzazione = Stabilizzazione.spenta
    var intensita = 0.5            // 0…1
    var fisheye = false
    var campoLente = 155.0         // gradi, diagonale (O3/O4 ~155°)
    var zoom = 1.0                 // 1…2
    var formato = Formato.f4x3
    var inquadratura = 0.0         // -1 (sinistra) … +1 (destra), quando il formato taglia i lati
    var logo = false
    var logoMio = false            // false: logo IMFPV; true: il file scelto
    var logoFile = "", logoNome = ""   // copia dentro Application Support; nome originale da mostrare
    var logoDim = 1.0              // 0,5…2
    var angoloLogo = 1             // 0 alto sx, 1 alto dx, 2 basso sx, 3 basso dx
    var luminosita = 0.0           // -1…+1
    var contrasto = 1.0            // 0…2
    var saturazione = 1.0          // 0…2
    var lut = ""                   // file .cube; vuoto = nessuna
    var lutForza = 1.0             // 0…1
    var registra = CosaRegistrare.uscita
    var replay = true
    // diretta (la chiave sta nel Portachiavi, mai qui)
    var servizio = 0               // indice in Servizio.tutti
    var serverMio = ""             // solo per Custom
    var kbit = 6000
    var audio = ImpAudio()
    var mostraUscita = false
    var hdmiSchermo = ""         // nome dello schermo esterno; vuoto = spento
    var hdmiUscita = true          // true: uscita elaborata; false: video grezzo
    var imtap = false              // true: video dal flusso H.265 di IM-TAP (TCP) invece del liveview DJI
    var imtapIndirizzo = "127.0.0.1:5901"

    private static let d = UserDefaults.standard
    static func carica() -> Impostazioni {
        var i = Impostazioni()
        guard d.object(forKey: "stab") != nil else { return i }
        i.stabilizzazione = Stabilizzazione(rawValue: d.integer(forKey: "stab")) ?? .spenta
        i.intensita = d.double(forKey: "intensita")
        i.fisheye = d.bool(forKey: "fisheye")
        i.campoLente = d.double(forKey: "campoLente")
        i.zoom = max(1, d.double(forKey: "zoom"))
        i.formato = Formato(rawValue: d.integer(forKey: "formato")) ?? .f4x3
        i.inquadratura = d.double(forKey: "inquadratura")
        i.logo = d.bool(forKey: "logo")
        i.logoMio = d.bool(forKey: "logoMio")
        i.logoFile = d.string(forKey: "logoFile") ?? ""; i.logoNome = d.string(forKey: "logoNome") ?? ""
        if d.object(forKey: "logoDim") != nil { i.logoDim = min(2, max(0.5, d.double(forKey: "logoDim"))) }
        i.angoloLogo = d.integer(forKey: "angoloLogo")
        i.registra = CosaRegistrare(rawValue: d.integer(forKey: "registra")) ?? .uscita
        i.replay = d.bool(forKey: "replay")
        if d.object(forKey: "contrasto") != nil {
            i.luminosita = d.double(forKey: "luminosita"); i.contrasto = d.double(forKey: "contrasto")
            i.saturazione = d.double(forKey: "saturazione")
        }
        i.servizio = min(max(0, d.integer(forKey: "servizio")), Servizio.tutti.count - 1)
        i.serverMio = d.string(forKey: "serverMio") ?? ""
        if d.integer(forKey: "kbit") > 0 { i.kbit = d.integer(forKey: "kbit") }
        i.audio.mic = d.string(forKey: "mic") ?? ""; i.audio.musica = d.string(forKey: "musica") ?? ""
        if d.object(forKey: "micVol") != nil { i.audio.micVol = d.double(forKey: "micVol") }
        if d.object(forKey: "musicaVol") != nil { i.audio.musicaVol = d.double(forKey: "musicaVol") }
        i.lut = d.string(forKey: "lut") ?? ""
        if d.object(forKey: "lutForza") != nil { i.lutForza = d.double(forKey: "lutForza") }
        i.hdmiSchermo = d.string(forKey: "hdmiSchermo") ?? ""
        if d.object(forKey: "hdmiUscita") != nil { i.hdmiUscita = d.bool(forKey: "hdmiUscita") }
        i.imtap = d.bool(forKey: "imtap")
        if let a = d.string(forKey: "imtapIndirizzo"), !a.isEmpty { i.imtapIndirizzo = a }
        if i.campoLente < 90 { i.campoLente = 155 }
        return i
    }
    func salva() {
        let d = Impostazioni.d
        d.set(stabilizzazione.rawValue, forKey: "stab"); d.set(intensita, forKey: "intensita")
        d.set(fisheye, forKey: "fisheye"); d.set(campoLente, forKey: "campoLente"); d.set(zoom, forKey: "zoom")
        d.set(formato.rawValue, forKey: "formato"); d.set(inquadratura, forKey: "inquadratura")
        d.set(logo, forKey: "logo"); d.set(angoloLogo, forKey: "angoloLogo")
        d.set(logoMio, forKey: "logoMio"); d.set(logoFile, forKey: "logoFile"); d.set(logoNome, forKey: "logoNome")
        d.set(logoDim, forKey: "logoDim")
        d.set(registra.rawValue, forKey: "registra"); d.set(replay, forKey: "replay")
        d.set(luminosita, forKey: "luminosita"); d.set(contrasto, forKey: "contrasto"); d.set(saturazione, forKey: "saturazione")
        d.set(servizio, forKey: "servizio"); d.set(serverMio, forKey: "serverMio"); d.set(kbit, forKey: "kbit")
        d.set(audio.mic, forKey: "mic"); d.set(audio.micVol, forKey: "micVol")
        d.set(audio.musica, forKey: "musica"); d.set(audio.musicaVol, forKey: "musicaVol")
        d.set(lut, forKey: "lut"); d.set(lutForza, forKey: "lutForza")
        d.set(hdmiSchermo, forKey: "hdmiSchermo"); d.set(hdmiUscita, forKey: "hdmiUscita")
        d.set(imtap, forKey: "imtap"); d.set(imtapIndirizzo, forKey: "imtapIndirizzo")
    }
}
