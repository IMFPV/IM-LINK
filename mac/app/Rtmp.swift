// Client RTMP/RTMPS minimo: solo pubblicazione (connect, createStream, publish, audio e video).
// Specifica pubblica Adobe RTMP 1.0. La chiave della diretta non finisce mai nei messaggi d'errore.
import Foundation
import Network

final class Rtmp {
    enum Guasto { case rete(String), rifiutato(String) }
    private let conn: NWConnection
    private let coda: DispatchQueue
    private let app: String, tcUrl: String, chiave: String
    private var rx = [UInt8]()
    private var fase = 0                     // 0 saluto, 1 comandi, 2 in onda, 3 chiusa
    private var stream: UInt32 = 0
    private var accettato = false            // il server ha accettato la connessione (manca la chiave)
    private var pezzoIn = 128                // dimensione dei pezzi in arrivo
    private let pezzoOut = 4096
    private var ricevuti = 0, confermati = 0, finestra = 2_500_000
    private struct Canale { var ts: UInt32 = 0, lung = 0, tipo: UInt8 = 0, corpo = [UInt8](), esteso = false }
    private var canali: [Int: Canale] = [:]
    private(set) var inVolo = 0              // byte non ancora accettati dalla rete
    private(set) var ultimoProgresso = adesso()
    private(set) var inviati = 0
    var pronto: () -> Void = {}
    var caduto: (Guasto) -> Void = { _ in }

    /// server: rtmp://host[:porta]/app oppure rtmps://…   nil se non è un indirizzo valido.
    init?(server: String, chiave: String, coda: DispatchQueue) {
        guard let u = URLComponents(string: server.trimmingCharacters(in: .whitespaces)), let host = u.host, !host.isEmpty,
              u.scheme == "rtmp" || u.scheme == "rtmps" else { return nil }
        let tls = u.scheme == "rtmps"
        let a = u.path.trimmingCharacters(in: CharacterSet(charactersIn: "/"))
        guard !a.isEmpty, let porta = NWEndpoint.Port(rawValue: UInt16(exactly: u.port ?? (tls ? 443 : 1935)) ?? 0) else { return nil }
        app = a; self.chiave = chiave; self.coda = coda
        tcUrl = "\(u.scheme!)://\(host)\(u.port.map { ":\($0)" } ?? "")/\(a)"
        let tcp = NWProtocolTCP.Options(); tcp.noDelay = true; tcp.connectionTimeout = 10
        conn = NWConnection(host: NWEndpoint.Host(host), port: porta, using: NWParameters(tls: tls ? NWProtocolTLS.Options() : nil, tcp: tcp))
    }

    func apri() {
        conn.stateUpdateHandler = { [weak self] s in
            guard let self = self else { return }
            switch s {
            case .ready: self.saluta(); self.leggi()
            case .failed(let e): self.guasto(.rete(Rtmp.spiega(e)))
            case .waiting(let e): self.guasto(.rete(Rtmp.spiega(e)))
            default: break
            }
        }
        conn.start(queue: coda)
        coda.asyncAfter(deadline: .now() + 15) { [weak self] in
            if let self = self, self.fase < 2 { self.guasto(.rete("the streaming server does not answer")) }
        }
    }

    private static func spiega(_ e: NWError) -> String {
        if case .dns = e { return "server not found. Is the Mac connected to the internet?" }
        if case .posix(let c) = e, c == .ENETDOWN || c == .ENETUNREACH || c == .EHOSTUNREACH { return "no internet connection" }
        return "cannot reach the streaming server"
    }

    private func guasto(_ g: Guasto) {
        guard fase != 3 else { return }
        fase = 3; conn.cancel(); caduto(g)
    }

    func chiudi() {
        guard fase != 3 else { return }
        if fase == 2 {
            comando([.testo("FCUnpublish"), .numero(6), .nullo, .testo(chiave)], 0)
            comando([.testo("deleteStream"), .numero(7), .nullo, .numero(Double(stream))], 0)
        }
        fase = 3
        coda.asyncAfter(deadline: .now() + 0.5) { self.conn.cancel() }
    }

    // MARK: rete

    private func scrivi(_ d: Data) {
        inVolo += d.count
        if inVolo == d.count { ultimoProgresso = adesso() }
        conn.send(content: d, completion: .contentProcessed { [weak self] e in
            guard let self = self else { return }
            self.inVolo -= d.count; self.inviati += d.count; self.ultimoProgresso = adesso()
            if e != nil { self.guasto(.rete("connection lost")) }
        })
    }

    private func leggi() {
        conn.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] d, _, fine, e in
            guard let self = self, self.fase != 3 else { return }
            if let d = d, !d.isEmpty { self.ricevuti += d.count; self.rx.append(contentsOf: d); self.smista() }
            if self.fase == 3 { return }
            if fine || e != nil { return self.guasto(.rete(self.accettato && self.fase == 1 ? "the server refused the stream. Check the stream key" : "the server closed the connection")) }
            if self.ricevuti - self.confermati > self.finestra / 2 {
                self.confermati = self.ricevuti
                self.messaggio(3, 2, 0, 0, Data(Rtmp.be32(UInt32(truncatingIfNeeded: self.ricevuti))))
            }
            self.leggi()
        }
    }

    private func saluta() {
        var d = Data([3]); d.append(Data(count: 8))
        for _ in 0..<1528 { d.append(UInt8.random(in: 0...255)) }
        scrivi(d)
    }

    private func smista() {
        if fase == 0 {
            guard rx.count >= 3073 else { return }
            guard rx[0] == 3 else { return guasto(.rifiutato("this is not an RTMP server")) }
            scrivi(Data(rx[1..<1537]))
            rx.removeFirst(3073)
            fase = 1
            messaggio(1, 2, 0, 0, Data(Rtmp.be32(UInt32(pezzoOut))))
            comando([.testo("connect"), .numero(1), .oggetto([
                ("app", .testo(app)), ("type", .testo("nonprivate")), ("flashVer", .testo("FMLE/3.0 (compatible; IM-LINK)")), ("tcUrl", .testo(tcUrl)),
            ])], 0)
        }
        while fase != 3, let (id, c) = prossimoPezzo() {
            if c.corpo.count >= c.lung {
                let corpo = c.corpo
                canali[id]!.corpo = []
                gestisci(c.tipo, corpo)
            }
        }
    }

    /// Legge un pezzo (chunk) da rx; nil se non è ancora arrivato tutto.
    private func prossimoPezzo() -> (Int, Canale)? {
        guard let b0 = rx.first else { return nil }
        var i = 1
        var id = Int(b0 & 0x3f)
        if id == 0 { guard rx.count > 1 else { return nil }; id = 64 + Int(rx[1]); i = 2 }
        else if id == 1 { guard rx.count > 2 else { return nil }; id = 64 + Int(rx[1]) + Int(rx[2]) * 256; i = 3 }
        let fmt = b0 >> 6
        let n = [11, 7, 3, 0][Int(fmt)]
        guard rx.count >= i + n else { return nil }
        var c = canali[id] ?? Canale()
        func b24(_ k: Int) -> UInt32 { UInt32(rx[k]) << 16 | UInt32(rx[k + 1]) << 8 | UInt32(rx[k + 2]) }
        if fmt < 3 { c.ts = b24(i); c.esteso = c.ts == 0xffffff }
        if fmt < 2 { c.lung = Int(b24(i + 3)); c.tipo = rx[i + 6] }
        i += n
        if c.esteso { guard rx.count >= i + 4 else { return nil }; i += 4 }
        let m = min(pezzoIn, max(0, c.lung - c.corpo.count))
        guard rx.count >= i + m else { return nil }
        c.corpo.append(contentsOf: rx[i..<(i + m)])
        rx.removeFirst(i + m)
        canali[id] = c
        return (id, c)
    }

    private func gestisci(_ tipo: UInt8, _ p: [UInt8]) {
        func n32() -> Int { p.count >= 4 ? Int(p[0]) << 24 | Int(p[1]) << 16 | Int(p[2]) << 8 | Int(p[3]) : 0 }
        switch tipo {
        case 1: pezzoIn = max(1, n32() & 0x7fffffff)
        case 5: finestra = max(100_000, n32())
        case 4 where p.count >= 6 && p[0] == 0 && p[1] == 6:          // ping -> pong
            messaggio(4, 2, 0, 0, Data([0, 7] + p[2..<6]))
        case 17 where p.count > 1: risposta(Array(p.dropFirst()))
        case 20: risposta(p)
        default: break
        }
    }

    private func risposta(_ p: [UInt8]) {
        var i = 0
        var v: [Amf] = []
        while let x = Amf.leggi(p, &i) { v.append(x) }
        guard let nome = v.first?.stringa else { return }
        let info = v.count > 3 ? v[3] : .nullo
        switch nome {
        case "_result" where v.count > 1:
            if v[1].num == 1 {
                accettato = true
                comando([.testo("releaseStream"), .numero(2), .nullo, .testo(chiave)], 0)
                comando([.testo("FCPublish"), .numero(3), .nullo, .testo(chiave)], 0)
                comando([.testo("createStream"), .numero(4), .nullo], 0)
            } else if v[1].num == 4 {
                stream = UInt32(max(0, min(1e9, info.num ?? 1)))
                comando([.testo("publish"), .numero(5), .nullo, .testo(chiave), .testo("live")], stream)
            }
        case "_error" where v.count > 1 && (v[1].num == 1 || v[1].num == 4):
            guasto(.rifiutato("the server refused the connection"))
        case "onStatus":
            let code = info["code"]?.stringa ?? ""
            if code == "NetStream.Publish.Start" { if fase == 1 { fase = 2; pronto() } }
            else if info["level"]?.stringa == "error" { guasto(.rifiutato("the server refused the stream. Check the stream key (\(code))")) }
        default: break
        }
    }

    // MARK: messaggi

    private static func be32(_ v: UInt32) -> [UInt8] { [UInt8(v >> 24), UInt8(v >> 16 & 255), UInt8(v >> 8 & 255), UInt8(v & 255)] }

    private func messaggio(_ tipo: UInt8, _ canale: UInt8, _ sid: UInt32, _ ts: UInt32, _ corpo: Data) {
        let est = ts >= 0xffffff
        let t = Rtmp.be32(est ? 0xffffff : ts), l = Rtmp.be32(UInt32(corpo.count)), s = Rtmp.be32(sid)
        var d = Data(capacity: corpo.count + 32 + corpo.count / pezzoOut * 5)
        d.append(contentsOf: [canale, t[1], t[2], t[3], l[1], l[2], l[3], tipo, s[3], s[2], s[1], s[0]])
        if est { d.append(contentsOf: Rtmp.be32(ts)) }
        var i = corpo.startIndex
        while i < corpo.endIndex {
            if i > corpo.startIndex { d.append(0xc0 | canale); if est { d.append(contentsOf: Rtmp.be32(ts)) } }
            let f = min(i + pezzoOut, corpo.endIndex)
            d.append(corpo[i..<f]); i = f
        }
        scrivi(d)
    }

    private func comando(_ v: [Amf], _ sid: UInt32) {
        var d = Data(); v.forEach { $0.scrivi(&d) }
        messaggio(20, 3, sid, 0, d)
    }

    func metadati(_ m: [(String, Amf)]) {
        var d = Data()
        Amf.testo("@setDataFrame").scrivi(&d); Amf.testo("onMetaData").scrivi(&d); Amf.oggetto(m).scrivi(&d)
        messaggio(18, 4, stream, 0, d)
    }
    func video(_ d: Data, _ ts: UInt32) { if fase == 2 { messaggio(9, 6, stream, ts, d) } }
    func audio(_ d: Data, _ ts: UInt32) { if fase == 2 { messaggio(8, 5, stream, ts, d) } }
}

/// Valori AMF0 (la codifica dei comandi RTMP).
enum Amf {
    case numero(Double), vero(Bool), testo(String), nullo, oggetto([(String, Amf)])
    var num: Double? { if case .numero(let n) = self { return n }; return nil }
    var stringa: String? { if case .testo(let t) = self { return t }; return nil }
    subscript(_ k: String) -> Amf? { if case .oggetto(let o) = self { return o.first { $0.0 == k }?.1 }; return nil }

    private static func nome(_ t: String, _ d: inout Data) {
        let u = Array(t.utf8.prefix(65535)); d.append(UInt8(u.count >> 8)); d.append(UInt8(u.count & 255)); d.append(contentsOf: u)
    }
    func scrivi(_ d: inout Data) {
        switch self {
        case .numero(let n): d.append(0); withUnsafeBytes(of: n.bitPattern.bigEndian) { d.append(contentsOf: $0) }
        case .vero(let b): d.append(contentsOf: [1, b ? 1 : 0])
        case .testo(let t): d.append(2); Amf.nome(t, &d)
        case .nullo: d.append(5)
        case .oggetto(let o):
            d.append(3)
            for (k, v) in o { Amf.nome(k, &d); v.scrivi(&d) }
            d.append(contentsOf: [0, 0, 9])
        }
    }

    private static func testoDa(_ p: [UInt8], _ i: inout Int) -> String? {
        guard i + 2 <= p.count else { return nil }
        let n = Int(p[i]) << 8 | Int(p[i + 1]); i += 2
        guard i + n <= p.count else { return nil }
        defer { i += n }
        return String(decoding: p[i..<(i + n)], as: UTF8.self)
    }
    static func leggi(_ p: [UInt8], _ i: inout Int, _ prof: Int = 0) -> Amf? {
        guard i < p.count, prof < 8 else { return nil }
        let t = p[i]; i += 1
        switch t {
        case 0, 11:
            guard i + 8 <= p.count else { return nil }
            var b: UInt64 = 0
            for k in 0..<8 { b = b << 8 | UInt64(p[i + k]) }
            i += t == 11 ? 10 : 8
            return .numero(Double(bitPattern: b))
        case 1: guard i < p.count else { return nil }; i += 1; return .vero(p[i - 1] != 0)
        case 2: return testoDa(p, &i).map { .testo($0) }
        case 5, 6: return .nullo
        case 3, 8:
            if t == 8 { i += 4 }
            var o: [(String, Amf)] = []
            while i + 3 <= p.count {
                if p[i] == 0, p[i + 1] == 0, p[i + 2] == 9 { i += 3; break }
                guard let k = testoDa(p, &i), let v = leggi(p, &i, prof + 1) else { return nil }
                o.append((k, v))
            }
            return .oggetto(o)
        default: return nil
        }
    }
}
