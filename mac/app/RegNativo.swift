// IM-TAP: il file "originale" è il flusso del drone copiato così com'è (H.264 o H.265, fino a
// 60 Mbit/s) dentro un MP4. Niente ricompressione: qualità identica al drone e Mac a riposo.
// Un file deve cominciare da un fotogramma chiave. Nel flusso del tap ne arrivano quasi mai, ma
// il tap ne manda uno a ogni nuova connessione: se manca, l'app si ricollega (main.swift).
// L'immagine grigia che il tap manda per prima (un solo NAL da ~2,4 MB) non vale come inizio.
import AVFoundation

final class RegNativo: Registrazione {
    private let coda = DispatchQueue(label: "regnativo")
    private let lucchetto = NSLock()
    private var vuole = false               // letto dal thread di decodifica
    private var scrittore: AVAssetWriter?
    private var ingresso: AVAssetWriterInput?
    private var ps: [Data?] = [nil, nil, nil]      // ultimi parametri visti (H.264: SPS, PPS; H.265: VPS, SPS, PPS)
    private var psFile: [Data?] = []               // quelli del file aperto
    private var hevcFile = false
    private var inizio = -1.0, ultimoPasso = -1
    private var saltaFinoChiave = false
    private var griglia: Int32 = 60
    private var buf = [UInt8]()
    private(set) var file: URL?
    private(set) var avviata = 0.0
    private(set) var scartate = 0

    var attiva: Bool { coda.sync { scrittore != nil } }
    /// Registrazione avviata ma ancora senza fotogramma chiave per cominciare.
    var aspettaChiave: Bool { coda.sync { scrittore != nil && ingresso == nil } }

    func avvia() -> String? {
        coda.sync {
            guard scrittore == nil else { return nil }
            avviata = adesso(); scartate = 0
            let e = apri()
            if e == nil { lucchetto.lock(); vuole = true; lucchetto.unlock() }
            return e
        }
    }

    private func apri() -> String? {
        do {
            try FileManager.default.createDirectory(at: Registratore.cartella, withIntermediateDirectories: true)
            let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd_HH-mm-ss"
            let base = "originale_\(f.string(from: Date()))"
            var u = Registratore.cartella.appendingPathComponent(base + ".mp4")
            var n = 2
            while FileManager.default.fileExists(atPath: u.path) {
                u = Registratore.cartella.appendingPathComponent("\(base)_\(n).mp4"); n += 1
            }
            let w = try AVAssetWriter(outputURL: u, fileType: .mp4)
            w.movieFragmentInterval = CMTime(value: 1, timescale: 1)
            file = u; scrittore = w; ingresso = nil
            inizio = -1; ultimoPasso = -1; saltaFinoChiave = false
            return nil
        } catch {
            return error.localizedDescription
        }
    }

    /// Dal thread di decodifica, per ogni fotogramma intero. Copia i byte e torna subito.
    /// Ritorna true se è un fotogramma chiave vero (non l'immagine grigia del tap).
    @discardableResult
    func pacchetto(_ p: UnsafePointer<UInt8>, _ n: Int, hevc: Bool, _ t: Double) -> Bool {
        lucchetto.lock(); let si = vuole; lucchetto.unlock()
        guard si, n > 0 else { return false }
        let cap = n + n / 2 + 64
        if buf.count < cap { buf = [UInt8](repeating: 0, count: cap) }
        var au = iml_au()
        let m = buf.withUnsafeMutableBufferPointer { iml_au_converti(p, Int32(n), hevc ? 1 : 0, $0.baseAddress, Int32(cap), &au) }
        guard m > 0 || au.psl.0 > 0 else { return false }
        let dati = Data(buf[0..<max(0, Int(m))])
        let off = [au.pso.0, au.pso.1, au.pso.2], len = [au.psl.0, au.psl.1, au.psl.2]
        let grigio = au.chiave != 0 && au.fette == 1 && n > 1_000_000
        let chiave = au.chiave != 0 && !grigio
        var nuovi: [Data?] = [nil, nil, nil]     // i parametri dell'immagine grigia sono diversi da quelli del drone: li salto
        if !grigio { for k in 0..<3 where len[k] > 0 { nuovi[k] = Data(bytes: p + Int(off[k]), count: Int(len[k])) } }
        coda.async { [self] in scrivi(dati, nuovi, hevc: hevc, chiave: chiave, grigio: grigio, t) }
        return chiave
    }

    private func scrivi(_ dati: Data, _ nuovi: [Data?], hevc: Bool, chiave: Bool, grigio: Bool, _ t: Double) {
        guard let w = scrittore else { return }
        // Dopo un ricollegamento il tap manda l'immagine grigia e, ~1 s dopo, un chiave vero: in mezzo
        // ci sono immagini costruite sul grigio. Nel file non le metto: resta una pausa.
        if grigio { saltaFinoChiave = true; return }
        if chiave { saltaFinoChiave = false } else if saltaFinoChiave { return }
        if hevc != hevcFile && ingresso == nil { ps = [nil, nil, nil]; hevcFile = hevc }
        for k in 0..<3 { if let d = nuovi[k] { ps[k] = d } }
        let servono = hevc ? 3 : 2
        let completi = ps.prefix(servono).allSatisfy { $0 != nil }
        // Parametri cambiati a metà. Il drone cambia lo SPS anche solo nei dati di velocità (15 → 25
        // nella temporizzazione, prove dic 2026): lì il file continua. Nuovo file solo se cambiano
        // codec o risoluzione, dal prossimo fotogramma chiave.
        if ingresso != nil && completi && Array(ps.prefix(servono)) != psFile {
            let prima = ingresso?.sourceFormatHint.map { CMVideoFormatDescriptionGetDimensions($0) }
            let dopo = formato(hevc).map { CMVideoFormatDescriptionGetDimensions($0) }
            if hevc != hevcFile || prima?.width != dopo?.width || prima?.height != dopo?.height {
                ricomincia(); return scrivi(dati, [nil, nil, nil], hevc: hevc, chiave: chiave, grigio: false, t)
            }
            psFile = Array(ps.prefix(servono))
        }
        if ingresso == nil {
            guard chiave, completi, dati.count > 0, let f = Cadenza.fpsNoto, let fmt = formato(hevc) else { return }
            let i = AVAssetWriterInput(mediaType: .video, outputSettings: nil, sourceFormatHint: fmt)
            i.expectsMediaDataInRealTime = true
            guard w.canAdd(i) else { return chiudi() }
            w.add(i)
            guard w.startWriting() else { return chiudi() }
            w.startSession(atSourceTime: .zero)
            ingresso = i; griglia = f; inizio = t; hevcFile = hevc
            psFile = Array(ps.prefix(servono))
            FileHandle.standardError.write("originale: \(hevc ? "H.265" : "H.264") copiato senza ricompressione, \(f) fps\n".data(using: .utf8)!)
        }
        guard let i = ingresso, dati.count > 0 else { return }
        guard i.isReadyForMoreMediaData else { scartate += 1; return }
        var passo = Int(((t - inizio) * Double(griglia)).rounded())
        if passo <= ultimoPasso { passo = ultimoPasso + 1 }
        ultimoPasso = passo
        guard let sb = campione(dati, passo, chiave: chiave), i.append(sb) else { scartate += 1; return }
    }

    private func formato(_ hevc: Bool) -> CMVideoFormatDescription? {
        let p = ps.prefix(hevc ? 3 : 2).compactMap { $0 }
        var fmt: CMVideoFormatDescription?
        // i puntatori devono restare validi durante la chiamata: tengo i Data vivi qui sotto
        let copie = p.map { [UInt8]($0) }
        let e: OSStatus = copie.withUnsafeBufferPointers { ptr, len in
            hevc ? CMVideoFormatDescriptionCreateFromHEVCParameterSets(allocator: nil, parameterSetCount: ptr.count, parameterSetPointers: ptr, parameterSetSizes: len, nalUnitHeaderLength: 4, extensions: nil, formatDescriptionOut: &fmt)
                 : CMVideoFormatDescriptionCreateFromH264ParameterSets(allocator: nil, parameterSetCount: ptr.count, parameterSetPointers: ptr, parameterSetSizes: len, nalUnitHeaderLength: 4, formatDescriptionOut: &fmt)
        }
        return e == noErr ? fmt : nil
    }

    private func campione(_ dati: Data, _ passo: Int, chiave: Bool) -> CMSampleBuffer? {
        var bb: CMBlockBuffer?
        guard CMBlockBufferCreateWithMemoryBlock(allocator: nil, memoryBlock: nil, blockLength: dati.count, blockAllocator: nil,
                                                 customBlockSource: nil, offsetToData: 0, dataLength: dati.count, flags: 0, blockBufferOut: &bb) == noErr,
              let b = bb else { return nil }
        let ok = dati.withUnsafeBytes { CMBlockBufferReplaceDataBytes(with: $0.baseAddress!, blockBuffer: b, offsetIntoDestination: 0, dataLength: dati.count) }
        guard ok == noErr, let fmt = ingresso?.sourceFormatHint else { return nil }
        var tempo = CMSampleTimingInfo(duration: CMTime(value: 1, timescale: griglia),
                                       presentationTimeStamp: CMTime(value: CMTimeValue(passo), timescale: griglia),
                                       decodeTimeStamp: .invalid)
        var dim = dati.count
        var sb: CMSampleBuffer?
        guard CMSampleBufferCreateReady(allocator: nil, dataBuffer: b, formatDescription: fmt, sampleCount: 1,
                                        sampleTimingEntryCount: 1, sampleTimingArray: &tempo, sampleSizeEntryCount: 1,
                                        sampleSizeArray: &dim, sampleBufferOut: &sb) == noErr, let s = sb else { return nil }
        if !chiave, let a = CMSampleBufferGetSampleAttachmentsArray(s, createIfNecessary: true), CFArrayGetCount(a) > 0 {
            let d = unsafeBitCast(CFArrayGetValueAtIndex(a, 0), to: CFMutableDictionary.self)
            CFDictionarySetValue(d, Unmanaged.passUnretained(kCMSampleAttachmentKey_NotSync).toOpaque(),
                                 Unmanaged.passUnretained(kCFBooleanTrue).toOpaque())
        }
        return s
    }

    private func ricomincia() {
        guard let w = scrittore, let i = ingresso else { return }
        i.markAsFinished()
        w.endSession(atSourceTime: CMTime(value: CMTimeValue(ultimoPasso + 1), timescale: griglia))
        w.finishWriting {}
        scrittore = nil; ingresso = nil
        _ = apri()
    }

    func ferma(_ fatto: @escaping (URL?) -> Void) {
        lucchetto.lock(); vuole = false; lucchetto.unlock()
        coda.async { [self] in
            guard let w = scrittore else { return DispatchQueue.main.async { fatto(nil) } }
            let u = file
            scrittore = nil
            guard let i = ingresso, w.status == .writing else {      // nessun fotogramma: niente file vuoto
                w.cancelWriting()
                if let u = u { try? FileManager.default.removeItem(at: u) }
                ingresso = nil
                return DispatchQueue.main.async { fatto(nil) }
            }
            i.markAsFinished(); ingresso = nil
            w.endSession(atSourceTime: CMTime(value: CMTimeValue(ultimoPasso + 1), timescale: griglia))
            w.finishWriting { DispatchQueue.main.async { fatto(u) } }
        }
    }

    private func chiudi() {
        NSLog("registrazione originale interrotta: %@", scrittore?.error.map { "\($0)" } ?? "formato non accettato")
        scrittore?.cancelWriting(); scrittore = nil; ingresso = nil
        lucchetto.lock(); vuole = false; lucchetto.unlock()
    }
}

private extension Array where Element == [UInt8] {
    /// Puntatori ai byte di ogni elemento, validi solo dentro la chiusura.
    func withUnsafeBufferPointers<R>(_ f: ([UnsafePointer<UInt8>], [Int]) -> R) -> R {
        func passo(_ i: Int, _ acc: [UnsafePointer<UInt8>]) -> R {
            if i == count { return f(acc, map(\.count)) }
            return self[i].withUnsafeBufferPointer { passo(i + 1, acc + [$0.baseAddress!]) }
        }
        return passo(0, [])
    }
}
