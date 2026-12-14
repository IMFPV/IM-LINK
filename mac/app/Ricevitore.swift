// IM-LINK Mac — ricezione UDP dai Goggles 3 (Share Liveview).
// Stessa logica e stessi byte di bin/glz-wifi-rx, copiati dalla cattura DJI Fly del 7 dic 2026:
// cambiano solo sessione e contatori. Nessun comando ai goggles: solo avvio e conferme.
import Foundation

func adesso() -> Double { Double(DispatchTime.now().uptimeNanoseconds) / 1e9 }

func esadecimale(_ s: String) -> [UInt8] {
    let c = Array(s)
    return stride(from: 0, to: c.count, by: 2).map { UInt8(String(c[$0...$0 + 1]), radix: 16)! }
}

enum Stato { case senzaRete, attesa, muto, video }
enum Via { case wifi, usb, imtap }

struct Statistiche {
    var stato = Stato.senzaRete
    var via = Via.wifi
    var erroreUsb = ""                                   // ultimo problema col cavo, per le prove
    var codec = ""                                       // IM-TAP: "H.264" o "H.265", visto nel flusso
    var byte = 0, persi = 0, ricevuti = 0, salti = 0     // totali dall'avvio dell'app
}

final class Ricevitore {
    static let avvio = esadecimale("3080f37f0000003c98ff64006400c005140000640000019001c00514000064"
        + "0014006400c00514000064000101040102")
    static let conferma = esadecimale("2280f37f0000042a180018000000000098ff98ff0000000098ff98ff000000000000")
    static let seme: UInt16 = 0xff98
    static let attesaBuco = 0.080      // attesa di un pacchetto mancante prima di saltarlo
    // Se la decodifica resta indietro più di così si butta e si riparte dal prossimo SPS.
    // Si misura il tempo e non i byte: con video pesanti un solo fotogramma intero (280 KB)
    // riempiva quasi il vecchio limite di 400 KB e l'app non riusciva più a ripartire (dic 2026).
    static let maxAttesa = 0.4         // secondi
    static let maxArretrato = 6_000_000 // byte, solo per non riempire la memoria

    let ip: String, porta: UInt16
    var consuma: (([UInt8], Bool, Double) -> Void)?      // dati, "c'è stato un salto", ora di arrivo

    private let lucchetto = NSLock()
    private var st = Statistiche()
    private let coda = NSCondition()
    private var pezzi: [([UInt8], Bool, Double)] = []
    private var arretrato = 0
    private var inLavoro: Double?      // ora di arrivo del pezzo che si sta decodificando
    private var cercaSPS = true        // si parte (o riparte) solo da un SPS
    private var salto = false
    private var hevcCoda = false       // i pezzi in coda vengono da IM-TAP
    private var codecNoto = false
    private var flussoH265 = false     // IM-TAP: il flusso è H.265 (altrimenti H.264), visto dal primo SPS/VPS
    private var ricollegaOra = false

    /// IM-TAP: chiude la connessione e si ricollega subito. A ogni nuova connessione il tap manda un
    /// fotogramma chiave: serve per cominciare il file "originale" (RegNativo).
    func ricollega() { coda.lock(); ricollegaOra = true; coda.unlock() }
    private func prendiRicollega() -> Bool { coda.lock(); defer { ricollegaOra = false; coda.unlock() }; return ricollegaOra }

    /// Decoder da usare: 0 = H.264 in software (liveview DJI), 1 = H.265 hardware, 2 = H.264 software con thread per slice.
    var modoDecoder: Int32 {
        coda.lock(); defer { coda.unlock() }
        return hevcCoda ? (flussoH265 ? 1 : 2) : 0
    }

    /// IM-TAP: legge un flusso H.264 o H.265 Annex-B su TCP (fino a 60 Mbit/s) invece del liveview DJI.
    /// Il flusso viene dai goggles con IM-TAP; l'app non manda niente ai goggles, legge e basta.
    var imtap: Bool {
        get { coda.lock(); defer { coda.unlock() }; return hevcCoda }
        set {
            coda.lock()
            if newValue != hevcCoda {
                hevcCoda = newValue
                arretrato -= pezzi.reduce(0) { $0 + $1.0.count }
                pezzi.removeAll(); cercaSPS = true
            }
            coda.unlock()
            cambia { $0.via = newValue ? .imtap : .wifi; $0.stato = .senzaRete; $0.erroreUsb = "" }
        }
    }
    private var _indirizzo = "127.0.0.1:5901"
    var imtapIndirizzo: String {
        get { lucchetto.lock(); defer { lucchetto.unlock() }; return _indirizzo }
        set { lucchetto.lock(); _indirizzo = newValue; lucchetto.unlock() }
    }

    init(ip: String, porta: UInt16) { self.ip = ip; self.porta = porta }

    var statistiche: Statistiche { lucchetto.lock(); defer { lucchetto.unlock() }; return st }
    private func cambia(_ f: (inout Statistiche) -> Void) { lucchetto.lock(); f(&st); lucchetto.unlock() }

    func parti() {
        // Due thread: se la decodifica rallenta, le conferme ai goggles continuano.
        let rx = Thread { [unowned self] in self.ricevi() }
        rx.qualityOfService = .userInteractive; rx.name = "ricezione"; rx.start()
        let de = Thread { [unowned self] in self.svuota() }
        de.qualityOfService = .userInteractive; de.name = "decodifica"; de.stackSize = 4 << 20; de.start()
        let tc = Thread { [unowned self] in self.riceviImtap() }
        tc.qualityOfService = .userInteractive; tc.name = "imtap"; tc.start()
    }

    /// Solo prove: legge un file H.264 (Annex-B) al posto dei goggles, al ritmo dato, in ciclo.
    /// Serve per provare la stabilizzazione su un volo vero registrato come "Original from goggles".
    func daFile(_ percorso: String, fps: Double) {
        guard let d = FileManager.default.contents(atPath: percorso) else { return print("file non trovato: \(percorso)") }
        let b = [UInt8](d)
        // inizio di ogni fotogramma: start code + slice (tipo 1 o 5) con first_mb_in_slice = 0
        var inizi: [Int] = []
        var i = 0, inizioParametri = -1
        while i + 4 < b.count {
            if b[i] == 0, b[i + 1] == 0, b[i + 2] == 1 {
                let z = i > 0 && b[i - 1] == 0 ? i - 1 : i
                let t = b[i + 3] & 0x1f
                if t == 7 || t == 8 || t == 9 || t == 6 { if inizioParametri < 0 { inizioParametri = z } }
                else if (t == 1 || t == 5) && b[i + 4] & 0x80 != 0 { inizi.append(inizioParametri >= 0 ? inizioParametri : z); inizioParametri = -1 }
                else if t == 1 || t == 5 { inizioParametri = -1 }
                i += 3
            } else { i += 1 }
        }
        guard inizi.count > 1 else { return print("nessun fotogramma in \(percorso)") }
        inizi.append(b.count)
        print("file: \(inizi.count - 1) fotogrammi a \(fps) fps")
        let th = Thread { [unowned self] in
            var prossimo = adesso()
            while true {
                for k in 0..<(inizi.count - 1) {
                    let pezzo = Array(b[inizi[k]..<inizi[k + 1]])
                    metti(pezzo, adesso())
                    cambia { $0.stato = .video; $0.byte += pezzo.count; $0.ricevuti += 1 }
                    prossimo += 1 / fps
                    let attesa = prossimo - adesso()
                    if attesa > 0 { Thread.sleep(forTimeInterval: attesa) }
                }
                coda.lock(); cercaSPS = true; coda.unlock()
            }
        }
        th.qualityOfService = .userInteractive; th.start()
        let de = Thread { [unowned self] in self.svuota() }
        de.qualityOfService = .userInteractive; de.stackSize = 4 << 20; de.start()
    }

    // MARK: coda verso la decodifica

    private func svuota() {
        while true {
            coda.lock()
            while pezzi.isEmpty { coda.wait() }
            let (d, s, t) = pezzi.removeFirst()
            inLavoro = t
            coda.unlock()
            autoreleasepool { consuma?(d, s, t) }
            coda.lock(); arretrato -= d.count; inLavoro = nil; coda.unlock()
        }
    }

    /// Inizio del primo SPS (H.264) o VPS (H.265), start code compreso (ricerca in C: veloce).
    private static func trovaSPS(_ d: [UInt8], hevc: Bool) -> Int? {
        let i = d.withUnsafeBufferPointer { iml_trova_parametri($0.baseAddress, Int32($0.count), hevc ? 1 : 0) }
        return i >= 0 ? Int(i) : nil
    }

    private func metti(_ dati: [UInt8], _ t: Double) {
        coda.lock(); defer { coda.unlock() }
        let vecchio = t - (inLavoro ?? pezzi.first?.2 ?? t)
        if (vecchio > Self.maxAttesa || arretrato > Self.maxArretrato) && !cercaSPS {
            arretrato -= pezzi.reduce(0) { $0 + $1.0.count }
            pezzi.removeAll()
            cercaSPS = true
            cambia { $0.salti += 1 }
        }
        var d = dati
        if cercaSPS {
            if hevcCoda {      // IM-TAP: H.264 (flusso nativo del drone) o H.265, lo dice il flusso
                var h: Int32 = 0
                let i = d.withUnsafeBufferPointer { iml_trova_flusso($0.baseAddress, Int32($0.count), &h) }
                guard i >= 0 else { return }
                d = Array(d[Int(i)...])
                if flussoH265 != (h != 0) || !codecNoto {
                    flussoH265 = h != 0; codecNoto = true
                    let c = h != 0 ? "H.265" : "H.264"
                    FileHandle.standardError.write("IM-TAP: flusso \(c)\n".data(using: .utf8)!)
                    cambia { $0.codec = c }
                }
            } else {
                guard let i = Self.trovaSPS(d, hevc: false) else { return }
                d = Array(d[i...])
            }
            cercaSPS = false
            salto = true
        }
        pezzi.append((d, salto, t))
        salto = false
        arretrato += d.count
        coda.signal()
    }

    // MARK: rete

    /// Il Mac ha un indirizzo nella stessa rete /24 dei goggles?
    private func inRete() -> Bool {
        if ip.hasPrefix("127.") { return true }
        let prefisso = ip.split(separator: ".").prefix(3).joined(separator: ".") + "."
        var lista: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&lista) == 0 else { return false }
        defer { freeifaddrs(lista) }
        var p = lista
        while let i = p {
            if let a = i.pointee.ifa_addr, a.pointee.sa_family == UInt8(AF_INET) {
                let s = a.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { String(cString: inet_ntoa($0.pointee.sin_addr)) }
                if s.hasPrefix(prefisso) { return true }
            }
            p = i.pointee.ifa_next
        }
        return false
    }

    private static func completa(_ p: [UInt8], _ sessione: UInt16) -> [UInt8] {
        var p = p
        p[2] = UInt8(sessione & 0xff); p[3] = UInt8(sessione >> 8)
        p[7] = p[0..<7].reduce(0, ^)
        return p
    }

    private static func u16(_ b: UnsafePointer<UInt8>, _ i: Int) -> UInt16 { UInt16(b[i]) | UInt16(b[i + 1]) << 8 }

    // Cavo USB-C: i goggles in "OTG Wired Connection to Computer" sono una scheda di rete (RNDIS)
    // che l'app guida da sola (usb.m). Sopra passa lo stesso protocollo UDP del Wi-Fi.
    private let usb = iml_usb_new()
    private var usbAperto = false
    var senzaUsb = false
    var scartiUsb: Int { Int(iml_usb_scartati(usb)) }

    private func ricevi() {
        let s = socket(AF_INET, SOCK_DGRAM, 0)
        for mb in [8, 6, 4, 2, 1] {
            var n = Int32(mb << 20)
            if setsockopt(s, SOL_SOCKET, SO_RCVBUF, &n, socklen_t(MemoryLayout<Int32>.size)) == 0 { break }
        }
        var tv = timeval(tv_sec: 0, tv_usec: 5000)
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
        var dest = sockaddr_in()
        dest.sin_family = sa_family_t(AF_INET)
        dest.sin_port = porta.bigEndian
        dest.sin_addr.s_addr = inet_addr(ip)

        func manda(_ p: [UInt8]) {      // se la rete è giù l'errore si ignora: si riprova
            if usbAperto { iml_usb_manda(usb, p, Int32(p.count)); return }
            _ = withUnsafePointer(to: &dest) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                    sendto(s, p, p.count, 0, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
                }
            }
        }

        var sessione: UInt16 = 0
        var risposto = false
        var atteso: UInt16?
        var inAnticipo: [UInt16: (Double, [UInt8])] = [:]
        var inizio = Self.seme, fine = Self.seme
        var ultimoAvvio = 0.0, ultimoVideo = 0.0, ultimaConferma = 0.0, ultimoControllo = -10.0
        var sessioneDa = 0.0
        var rete = false

        func nuovaSessione(_ ora: Double) {
            sessione = UInt16.random(in: 0x1000...0xfff0) & 0xfff8
            risposto = false; atteso = nil; inAnticipo.removeAll()
            inizio = Self.seme; fine = Self.seme
            coda.lock(); cercaSPS = true; coda.unlock()
            manda(Self.completa(Self.avvio, sessione))
            ultimoAvvio = ora; ultimoVideo = ora; sessioneDa = ora
        }

        var buf = [UInt8](repeating: 0, count: 65536)
        while true {
            if imtap {      // IM-TAP attivo: il liveview DJI e il cavo restano chiusi
                if usbAperto { iml_usb_chiudi(usb); usbAperto = false }
                rete = false
                Thread.sleep(forTimeInterval: 0.3); continue
            }
            var ora = adesso()
            if ora - ultimoControllo > 1 {
                ultimoControllo = ora
                // il cavo ha la precedenza sul Wi-Fi
                if usbAperto && iml_usb_aperto(usb) == 0 {
                    iml_usb_chiudi(usb); usbAperto = false; rete = false
                    cambia { $0.erroreUsb = "cable unplugged" }
                    FileHandle.standardError.write("USB: cavo staccato\n".data(using: .utf8)!)
                }
                if !usbAperto && !senzaUsb && iml_usb_presente() != 0 {
                    if iml_usb_apri(usb) != 0 {
                        usbAperto = true; rete = false
                        cambia { $0.erroreUsb = "" }
                        FileHandle.standardError.write("USB: goggles aperti col cavo\n".data(using: .utf8)!)
                    } else {
                        let e = String(cString: iml_usb_errore(usb))
                        if e != statistiche.erroreUsb { FileHandle.standardError.write("USB: \(e)\n".data(using: .utf8)!) }
                        cambia { $0.erroreUsb = e }
                    }
                }
                let c = usbAperto || inRete()
                cambia { $0.via = usbAperto ? .usb : .wifi }
                if c && !rete { rete = true; nuovaSessione(ora) }
                rete = c
                if !c { cambia { $0.stato = .senzaRete } }
            }
            if !rete { Thread.sleep(forTimeInterval: 0.2); continue }

            // Video fermo da 2 s, oppure nessun video da 10 s nonostante gli avvii: sessione nuova.
            if atteso != nil && ora - ultimoVideo > 2 {
                nuovaSessione(ora)
                cambia { $0.stato = .attesa }
            } else if atteso == nil && ora - sessioneDa > 10 {
                let muto = risposto
                nuovaSessione(ora)
                cambia { $0.stato = muto ? .muto : .attesa }
            } else if atteso == nil && statistiche.stato == .senzaRete {
                cambia { $0.stato = .attesa }
            }

            let n = usbAperto ? Int(iml_usb_ricevi(usb, &buf, Int32(buf.count), 5)) : recv(s, &buf, buf.count, 0)
            ora = adesso()
            if n >= 8 {
                buf.withUnsafeBufferPointer { b in
                    let p = b.baseAddress!
                    var x: UInt8 = 0
                    for i in 0..<7 { x ^= p[i] }
                    guard Int(Self.u16(p, 0) & 0x7fff) == n, x == p[7],
                          p[6] == 0 || Self.u16(p, 2) == sessione || !risposto else { return }
                    if p[6] == 0 {
                        risposto = true
                    } else if p[6] == 2 && n > 0x14 {
                        let seq = Self.u16(p, 4) & 0xfff8       // bit bassi = ritrasmissione
                        if atteso == nil { atteso = seq }
                        if seq &- atteso! < 0x8000 && inAnticipo[seq] == nil {
                            inAnticipo[seq] = (ora, Array(b[0x14..<n]))
                            if seq &- fine < 0x8000 { fine = seq }
                        }
                    }
                }
            }
            while let a = atteso, !inAnticipo.isEmpty {
                if let (t, d) = inAnticipo.removeValue(forKey: a) {
                    metti(d, t)
                    inizio = a; ultimoVideo = ora
                    atteso = a &+ 8
                    cambia { $0.stato = .video; $0.byte += d.count; $0.ricevuti += 1 }
                } else if ora - inAnticipo.values.map({ $0.0 }).min()! > Self.attesaBuco {
                    atteso = a &+ 8
                    cambia { $0.persi += 1 }
                } else { break }
            }
            if ora - ultimaConferma >= 0.025 {
                var c = Self.conferma
                c[8] = UInt8(inizio & 0xff); c[9] = UInt8(inizio >> 8)
                c[10] = UInt8(fine & 0xff); c[11] = UInt8(fine >> 8)
                manda(Self.completa(c, sessione))
                ultimaConferma = ora
            }
            if atteso == nil && ora - ultimoAvvio > 1 {
                manda(Self.completa(Self.avvio, sessione))
                ultimoAvvio = ora
            }
        }
    }

    // MARK: IM-TAP (TCP, H.264 o H.265)

    private func riceviImtap() {
        var adbProvato = -10.0
        var buf = [UInt8](repeating: 0, count: 256 << 10)
        while true {
            guard imtap else { Thread.sleep(forTimeInterval: 0.3); continue }
            let a = imtapIndirizzo
            let parti = a.split(separator: ":")
            let host = parti.first.map(String.init) ?? "127.0.0.1"
            let porta = parti.count > 1 ? UInt16(parti[1]) ?? 5901 : 5901
            let s = Self.collega(host, porta)
            if s < 0 {
                cambia { $0.stato = .senzaRete; $0.erroreUsb = "IM-TAP: no stream on \(host):\(porta)" }
                // goggles sul cavo: il flusso arriva attraverso adb (adb forward tcp:5901 tcp:5901)
                if host.hasPrefix("127.") && adesso() - adbProvato > 5 { adbProvato = adesso(); Self.adbForward(porta) }
                Thread.sleep(forTimeInterval: 1); continue
            }
            FileHandle.standardError.write("IM-TAP: collegato a \(host):\(porta)\n".data(using: .utf8)!)
            cambia { $0.stato = .attesa; $0.erroreUsb = "" }
            coda.lock(); cercaSPS = true; coda.unlock()
            // I pezzi TCP vanno così come sono al decoder: è il parser di libavcodec (in C) a
            // ricomporre i fotogrammi. Tagliarli qui in Swift era troppo lento.
            var ultimoDato = adesso(), datiQui = 0, chiesto = false
            _ = prendiRicollega()
            while imtap && imtapIndirizzo == a {
                if prendiRicollega() { chiesto = true; break }
                let n = recv(s, &buf, buf.count, 0)
                let ora = adesso()
                if n > 0 {
                    metti(Array(buf[0..<n]), ora); ultimoDato = ora; datiQui += n
                    cambia { $0.stato = .video; $0.byte += n; $0.ricevuti += 1 }
                } else if n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK) || ora - ultimoDato > 3 {
                    break    // chiuso, errore o niente dati da 3 s: si ricollega
                }
            }
            close(s)
            FileHandle.standardError.write((chiesto ? "IM-TAP: ricollego per un fotogramma chiave\n" : "IM-TAP: scollegato\n").data(using: .utf8)!)
            if chiesto { continue }
            // Cavo staccato e riattaccato: il vecchio "adb forward" può restare in ascolto sul Mac ma
            // non portare più ai goggles (si collega e si chiude subito, zero byte). Lo si rifà.
            if datiQui == 0 && host.hasPrefix("127.") && adesso() - adbProvato > 3 {
                adbProvato = adesso(); Self.adbForward(porta, rifai: true)
            }
            Thread.sleep(forTimeInterval: 0.5)
        }
    }

    /// Connessione TCP con attesa massima di 2 s. -1 se non risponde.
    private static func collega(_ host: String, _ porta: UInt16) -> Int32 {
        let s = socket(AF_INET, SOCK_STREAM, 0)
        guard s >= 0 else { return -1 }
        var a = sockaddr_in()
        a.sin_family = sa_family_t(AF_INET); a.sin_port = porta.bigEndian; a.sin_addr.s_addr = inet_addr(host)
        let fl = fcntl(s, F_GETFL, 0); _ = fcntl(s, F_SETFL, fl | O_NONBLOCK)
        let r = withUnsafePointer(to: &a) { $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(s, $0, socklen_t(MemoryLayout<sockaddr_in>.size)) } }
        if r != 0 {
            guard errno == EINPROGRESS else { close(s); return -1 }
            var p = pollfd(fd: s, events: Int16(POLLOUT), revents: 0)
            var e: Int32 = 0; var l = socklen_t(MemoryLayout<Int32>.size)
            guard poll(&p, 1, 2000) == 1, getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &l) == 0, e == 0 else { close(s); return -1 }
        }
        _ = fcntl(s, F_SETFL, fl)
        var tv = timeval(tv_sec: 0, tv_usec: 500_000)
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
        var uno: Int32 = 1
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &uno, socklen_t(MemoryLayout<Int32>.size))
        var mb = Int32(4 << 20)
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &mb, socklen_t(MemoryLayout<Int32>.size))
        return s
    }

    /// "adb forward tcp:P tcp:P" se adb è installato (Homebrew o Android SDK). Non cambia niente sui goggles.
    private static func adbForward(_ porta: UInt16, rifai: Bool = false) {
        let percorsi = ["/opt/homebrew/bin/adb", "/usr/local/bin/adb", NSHomeDirectory() + "/Library/Android/sdk/platform-tools/adb"]
        guard let adb = percorsi.first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else { return }
        if rifai { esegui(adb, ["forward", "--remove", "tcp:\(porta)"]) }
        esegui(adb, ["forward", "tcp:\(porta)", "tcp:\(porta)"])
    }

    private static func esegui(_ adb: String, _ argomenti: [String]) {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: adb)
        p.arguments = argomenti
        p.standardOutput = FileHandle.nullDevice; p.standardError = FileHandle.nullDevice
        try? p.run()
        let fine = adesso() + 5
        while p.isRunning && adesso() < fine { Thread.sleep(forTimeInterval: 0.1) }
        if p.isRunning { p.terminate() }
    }
}
