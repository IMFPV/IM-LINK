// Diretta: prende le immagini dell'uscita, le comprime (H.264 hardware), aggiunge l'audio (AAC) e le manda via RTMP.
// Se la rete rallenta scarta fotogrammi e abbassa la qualità; se cade si ricollega da sola.
import AVFoundation
import VideoToolbox

struct Servizio {
    let nome: String, server: String         // server vuoto = lo scrive l'utente
    static let tutti = [Servizio(nome: "YouTube", server: "rtmps://a.rtmps.youtube.com:443/live2"),
                        Servizio(nome: "Twitch", server: "rtmp://live.twitch.tv/app"),
                        Servizio(nome: "Facebook", server: "rtmps://live-api-s.facebook.com:443/rtmp"),
                        Servizio(nome: "Custom", server: "")]
}

final class Diretta {
    struct Stato { var attiva = false, inOnda = false, testo = "Off", secondi = 0, mbit = 0.0, saltati = 0 }
    let audio = Audio()
    var fallita: ((String) -> Void)?          // sul thread principale
    var livello: ((Float) -> Void)?           // sul thread principale, 10 volte al secondo

    private let coda = DispatchQueue(label: "diretta", qos: .userInitiated)
    private let lucchetto = NSLock()
    private var stato_ = Stato()
    private var server = "", chiave = "", kbitMax = 6000, kbit = 6000.0, dimNera = (1920, 1080)
    private var voluta = false, statoInOnda = false, maiInOnda = true, inizio = 0.0
    private var rtmp: Rtmp?, giro = 0
    private var vt: VTCompressionSession?, dim = (0, 0), forzaChiave = false, intestazione: Data?
    private var t0 = 0.0, ultimoTs: UInt32 = 0, primoFot = true
    private var ultima: CVPixelBuffer?, tUltima = 0.0
    private var salto = false, saltati = 0, tCambio = 0.0
    private var aac: AVAudioConverter?, blocchi = 0, aacTesta = false
    private var timer: DispatchSourceTimer?
    private var byte0 = 0, tByte = 0.0, mbit = 0.0, tLivello = 0.0

    var stato: Stato { lucchetto.lock(); defer { lucchetto.unlock() }; return stato_ }
    var attiva: Bool { stato.attiva }

    private func pubblica(_ testo: String) {
        lucchetto.lock()
        stato_ = Stato(attiva: voluta, inOnda: statoInOnda, testo: testo, secondi: maiInOnda ? 0 : Int(adesso() - inizio), mbit: mbit, saltati: saltati)
        lucchetto.unlock()
    }

    func avvia(server: String, chiave: String, kbit: Int, dim: (Int, Int), audio a: ImpAudio) {
        lucchetto.lock(); stato_ = Stato(attiva: true, testo: "Connecting…"); lucchetto.unlock()
        coda.async { [self] in
            guard !voluta else { return }
            self.server = server; self.chiave = chiave; kbitMax = kbit; self.kbit = Double(kbit); dimNera = dim
            voluta = true; statoInOnda = false; maiInOnda = true; saltati = 0; mbit = 0; ultima = nil
            audio.errore = { e in DispatchQueue.main.async { self.fallitaAudio?(e) } }
            audio.aggiorna(a)
            let t = DispatchSource.makeTimerSource(queue: coda)
            t.schedule(deadline: .now(), repeating: 0.01, leeway: .milliseconds(3))
            t.setEventHandler { [weak self] in self?.tic() }
            t.resume(); timer = t
            collega()
        }
    }
    var fallitaAudio: ((String) -> Void)?

    func audioCambiato(_ a: ImpAudio) { coda.async { [self] in if voluta { audio.aggiorna(a) } } }

    func ferma() {
        coda.async { [self] in
            guard voluta else { return }
            spegni()
        }
    }

    private func spegni() {
        voluta = false; statoInOnda = false; giro += 1
        timer?.cancel(); timer = nil
        rtmp?.chiudi(); rtmp = nil
        chiudiVideo(); aac = nil; ultima = nil; chiave = ""
        audio.ferma()
        pubblica("Off")
        DispatchQueue.main.async { self.livello?(0) }
    }

    private func collega() {
        giro += 1
        let g = giro
        guard let r = Rtmp(server: server, chiave: chiave, coda: coda) else { return cade(.rifiutato("the server address is not valid"), g) }
        rtmp = r
        pubblica(maiInOnda ? "Connecting…" : "Reconnecting…")
        r.pronto = { [weak self] in if let s = self, s.giro == g { s.parte() } }
        r.caduto = { [weak self] e in self?.cade(e, g) }
        r.apri()
    }

    private func parte() {
        statoInOnda = true
        if maiInOnda { maiInOnda = false; inizio = adesso() }
        t0 = adesso(); ultimoTs = 0; primoFot = true; intestazione = nil; blocchi = 0; aacTesta = false; salto = false
        byte0 = 0; tByte = t0; tCambio = t0; kbit = Double(kbitMax)
        chiudiVideo()
        let d = ultima.map { (CVPixelBufferGetWidth($0), CVPixelBufferGetHeight($0)) } ?? dimNera
        rtmp?.metadati([("width", .numero(Double(d.0))), ("height", .numero(Double(d.1))), ("framerate", .numero(60)),
                        ("videocodecid", .numero(7)), ("videodatarate", .numero(Double(kbitMax))),
                        ("audiocodecid", .numero(10)), ("audiodatarate", .numero(128)), ("audiosamplerate", .numero(48000)),
                        ("audiosamplesize", .numero(16)), ("stereo", .vero(true)), ("encoder", .testo("IM-LINK Mac"))])
        let f = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 2)!
        aac = AVAudioFormat(settings: [AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: 48000, AVNumberOfChannelsKey: 2])
            .flatMap { AVAudioConverter(from: f, to: $0) }
        aac?.bitRate = 128_000
        pubblica("On air")
    }

    private func cade(_ g: Rtmp.Guasto, _ n: Int) {
        guard voluta, n == giro else { return }
        statoInOnda = false; mbit = 0; chiudiVideo(); aac = nil
        rtmp = nil
        let m: String, definitivo: Bool
        switch g {
        case .rete(let t): (m, definitivo) = (t, maiInOnda)
        case .rifiutato(let t): (m, definitivo) = (t, maiInOnda)
        }
        if definitivo {
            spegni()
            DispatchQueue.main.async { self.fallita?(m) }
            return
        }
        NSLog("diretta: %@, riprovo", m)
        pubblica("Reconnecting…")
        coda.asyncAfter(deadline: .now() + 3) { [self] in if voluta, n == giro { collega() } }
    }

    // MARK: ogni 10 ms

    private func tic() {
        let ora = adesso()
        if ora - tLivello > 0.1 { tLivello = ora; let p = audio.picco; DispatchQueue.main.async { self.livello?(p) } }
        guard statoInOnda, let r = rtmp else { return }
        while Double(blocchi * Audio.blocco) / 48000 <= ora - t0 { mandaAudio(r) }
        // goggles fermi o scollegati: la diretta resta viva con l'ultima immagine (o nero)
        if ora - tUltima > 0.5, !salto {
            if ultima == nil { ultima = Diretta.nera(dimNera) }
            if let u = ultima { comprimi(u, ora, ripetuta: true); tUltima = ora - 0.4 }
        }
        if ora - tByte >= 1 {
            mbit = Double(r.inviati - byte0) * 8 / (ora - tByte) / 1e6
            byte0 = r.inviati; tByte = ora
            pubblica("On air")
            if r.inVolo > 0 && ora - r.ultimoProgresso > 10 { r.chiudi(); return cade(.rete("the connection is stuck"), giro) }
            if !salto, kbit < Double(kbitMax), ora - tCambio > 20 { tCambio = ora; qualita(min(Double(kbitMax), kbit * 1.15)) }
        }
    }

    private static func nera(_ d: (Int, Int)) -> CVPixelBuffer? {
        var p: CVPixelBuffer?
        CVPixelBufferCreate(nil, d.0, d.1, kCVPixelFormatType_32BGRA, [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary, &p)
        if let p = p {
            CVPixelBufferLockBaseAddress(p, [])
            memset(CVPixelBufferGetBaseAddress(p)!, 0, CVPixelBufferGetBytesPerRow(p) * d.1)
            CVPixelBufferUnlockBaseAddress(p, [])
        }
        return p
    }

    // MARK: video

    /// Dal thread dell'uscita, per ogni immagine: non blocca.
    func aggiungi(_ pb: CVPixelBuffer) {
        guard attiva else { return }
        let t = adesso()
        coda.async { [self] in
            guard voluta else { return }
            ultima = pb; tUltima = t
            if statoInOnda { comprimi(pb, t, ripetuta: false) }
        }
    }

    private func qualita(_ k: Double) {
        kbit = max(1000, k)
        if let v = vt { VTSessionSetProperty(v, key: kVTCompressionPropertyKey_AverageBitRate, value: Int(kbit * 1000) as CFNumber) }
    }

    private func comprimi(_ pb: CVPixelBuffer, _ t: Double, ripetuta: Bool) {
        guard let r = rtmp, t >= t0 else { return }
        // rete lenta: salto fotogrammi finché la coda si svuota, poi riparto da un fotogramma chiave
        let secondo = kbit * 125
        if salto {
            if Double(r.inVolo) > secondo * 0.3 { saltati += 1; return }
            salto = false; forzaChiave = true
        } else if Double(r.inVolo) > secondo * 1.5 {
            salto = true; saltati += 1; tCambio = t; qualita(kbit * 0.7); return
        }
        let d = (CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb))
        if vt == nil || d != dim { apriVideo(d) }
        guard let v = vt else { return }
        var ts = UInt32((t - t0) * 1000)
        if !primoFot, ts <= ultimoTs { ts = ultimoTs + 1 }
        primoFot = false; ultimoTs = ts
        let opz = forzaChiave ? [kVTEncodeFrameOptionKey_ForceKeyFrame: true] as CFDictionary : nil
        forzaChiave = false
        let g = giro
        VTCompressionSessionEncodeFrame(v, imageBuffer: pb, presentationTimeStamp: CMTime(value: CMTimeValue(ts), timescale: 1000),
                                        duration: .invalid, frameProperties: opz, infoFlagsOut: nil) { [weak self] st, _, sb in
            guard st == noErr, let sb = sb, let self = self else { return }
            self.coda.async { if self.giro == g { self.mandaVideo(sb) } }
        }
    }

    private func chiudiVideo() {
        if let v = vt { VTCompressionSessionInvalidate(v) }
        vt = nil; dim = (0, 0)
    }

    private func apriVideo(_ d: (Int, Int)) {
        chiudiVideo()
        var s: VTCompressionSession?
        guard VTCompressionSessionCreate(allocator: nil, width: Int32(d.0), height: Int32(d.1), codecType: kCMVideoCodecType_H264,
                                         encoderSpecification: nil, imageBufferAttributes: nil, compressedDataAllocator: nil,
                                         outputCallback: nil, refcon: nil, compressionSessionOut: &s) == noErr, let s = s else { return }
        func m(_ k: CFString, _ v: CFTypeRef) { VTSessionSetProperty(s, key: k, value: v) }
        m(kVTCompressionPropertyKey_RealTime, kCFBooleanTrue)
        m(kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse)
        m(kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_High_AutoLevel)
        m(kVTCompressionPropertyKey_AverageBitRate, Int(kbit * 1000) as CFNumber)
        m(kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, 2 as CFNumber)
        m(kVTCompressionPropertyKey_MaxKeyFrameInterval, 120 as CFNumber)
        m(kVTCompressionPropertyKey_ExpectedFrameRate, 60 as CFNumber)
        m(kVTCompressionPropertyKey_ColorPrimaries, kCVImageBufferColorPrimaries_ITU_R_709_2)
        m(kVTCompressionPropertyKey_TransferFunction, kCVImageBufferTransferFunction_ITU_R_709_2)
        m(kVTCompressionPropertyKey_YCbCrMatrix, kCVImageBufferYCbCrMatrix_ITU_R_709_2)
        VTCompressionSessionPrepareToEncodeFrames(s)
        vt = s; dim = d
    }

    private func mandaVideo(_ sb: CMSampleBuffer) {
        guard statoInOnda, let r = rtmp, let f = CMSampleBufferGetFormatDescription(sb), let b = CMSampleBufferGetDataBuffer(sb) else { return }
        let ts = UInt32(max(0, CMSampleBufferGetPresentationTimeStamp(sb).seconds * 1000 + 0.5))
        let all = CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false) as? [[CFString: Any]]
        let chiave = !(all?.first?[kCMSampleAttachmentKey_NotSync] as? Bool ?? false)
        if chiave, let e = CMFormatDescriptionGetExtension(f, extensionKey: kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms) as? [String: Any],
           let avcC = e["avcC"] as? Data, avcC != intestazione {
            intestazione = avcC
            r.video(Data([0x17, 0, 0, 0, 0]) + avcC, ts)
        }
        guard intestazione != nil else { return }
        let n = CMBlockBufferGetDataLength(b)
        var d = Data(count: 5 + n)
        d[0] = chiave ? 0x17 : 0x27; d[1] = 1
        d.withUnsafeMutableBytes { p in _ = CMBlockBufferCopyDataBytes(b, atOffset: 0, dataLength: n, destination: p.baseAddress! + 5) }
        r.video(d, ts)
    }

    // MARK: audio

    private func mandaAudio(_ r: Rtmp) {
        let n = Audio.blocco
        let (s, d) = audio.prossimo()
        let ts = UInt32(Double(blocchi * n) / 48)
        blocchi += 1
        guard let c = aac, let pcm = AVAudioPCMBuffer(pcmFormat: c.inputFormat, frameCapacity: AVAudioFrameCount(n)), let ch = pcm.floatChannelData else { return }
        pcm.frameLength = AVAudioFrameCount(n)
        s.withUnsafeBufferPointer { ch[0].update(from: $0.baseAddress!, count: n) }
        d.withUnsafeBufferPointer { ch[1].update(from: $0.baseAddress!, count: n) }
        if !aacTesta { aacTesta = true; r.audio(Data([0xaf, 0, 0x11, 0x90]), 0) }      // AAC-LC, 48 kHz, stereo
        let out = AVAudioCompressedBuffer(format: c.outputFormat, packetCapacity: 4, maximumPacketSize: c.maximumOutputPacketSize)
        var dato = false
        var err: NSError?
        c.convert(to: out, error: &err) { _, st in
            if dato { st.pointee = .noDataNow; return nil }
            dato = true; st.pointee = .haveData; return pcm
        }
        guard out.packetCount > 0, let pd = out.packetDescriptions else { return }
        for k in 0..<Int(out.packetCount) {
            let p = pd[k]
            r.audio(Data([0xaf, 1]) + Data(bytes: out.data + Int(p.mStartOffset), count: Int(p.mDataByteSize)), ts + UInt32(k * 21))
        }
    }
}

/// Chiave della diretta nel Portachiavi del Mac: mai nei file né nelle preferenze.
enum Portachiavi {
    private static func base(_ conto: String) -> [String: Any] {
        [kSecClass as String: kSecClassGenericPassword, kSecAttrService as String: "IM-LINK Mac live", kSecAttrAccount as String: conto]
    }
    static func leggi(_ conto: String) -> String? {
        var q = base(conto); q[kSecReturnData as String] = true
        var r: CFTypeRef?
        guard SecItemCopyMatching(q as CFDictionary, &r) == errSecSuccess, let d = r as? Data else { return nil }
        return String(data: d, encoding: .utf8)
    }
    static func scrivi(_ conto: String, _ v: String) -> Bool {
        SecItemDelete(base(conto) as CFDictionary)
        if v.isEmpty { return true }
        var q = base(conto); q[kSecValueData as String] = Data(v.utf8)
        return SecItemAdd(q as CFDictionary, nil) == errSecSuccess
    }
}
