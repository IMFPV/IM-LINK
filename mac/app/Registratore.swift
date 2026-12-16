// Registrazione su file: le immagini già decodificate vanno all'encoder hardware del Mac (VideoToolbox).
// Perché non copia diretta del flusso dei goggles: ha un solo fotogramma chiave all'inizio della
// condivisione, quindi un file che parte a metà non si apre in QuickTime né in DaVinci.
// Eccezione: con IM-TAP il file "originale" è il flusso del drone copiato com'è (RegNativo.swift).
// L'MP4 è a frammenti di 1 s: se l'app si chiude male, il file resta leggibile fino all'ultimo secondo.
import AVFoundation

/// Velocità vera della sorgente (24/25/30/50/60 fps), misurata sulle ultime ~100 immagini.
/// I file usano questa griglia: con una griglia fissa a 60 un flusso a 50 fps veniva scritto con
/// intervalli di 17 e 33 ms alternati, e nelle panoramiche lente si vedeva uno scatto (dic 2026).
enum Cadenza {
    private static let lucchetto = NSLock()
    private static var tempi: [Double] = []
    private static var noto: Int32?
    static func segna(_ t: Double) {
        lucchetto.lock(); tempi.append(t); if tempi.count > 400 { tempi.removeFirst(tempi.count - 400) }; lucchetto.unlock()
    }
    /// Immagini contate nell'ultimo secondo (contare regge i pacchetti TCP che portano più immagini
    /// insieme). nil se il video non scorre da almeno 3 s, o non è regolare.
    static var fps: Int32? {
        lucchetto.lock(); defer { lucchetto.unlock() }
        let ora = adesso()
        // tre secondi uguali uno dopo l'altro: all'avvio la coda TCP fa arrivare raffiche (81, 48, 29 fps
        // nelle prove) e con finestre sovrapposte un file finiva a 25 invece che a 50 fps (dic 2026)
        guard let primo = tempi.first, let ultimo = tempi.last, ora - ultimo < 0.3, ultimo - primo > 3 else { return nil }
        let n1 = tempi.filter { $0 > ora - 1 }.count, n2 = tempi.filter { $0 > ora - 2 && $0 <= ora - 1 }.count
        let n3 = tempi.filter { $0 > ora - 3 && $0 <= ora - 2 }.count
        let tolto = max(3, n1 / 10)
        guard n1 >= 15, abs(n1 - n2) <= tolto, abs(n1 - n3) <= tolto else { return nil }
        let f = Double(n1)
        // 100: O4 in modalità racing (1080p 100 fps)
        let g: Int32 = [24, 25, 30, 50, 60, 100, 120].min(by: { abs(Double($0) - f) < abs(Double($1) - f) })!
        noto = g
        return g
    }
    /// L'ultima velocità misurata, anche se in questo momento il video si è fermato (ricollegamento).
    static var fpsNoto: Int32? { fps ?? { lucchetto.lock(); defer { lucchetto.unlock() }; return noto }() }
}

/// Quello che il pulsante Record avvia e ferma.
protocol Registrazione: AnyObject {
    var attiva: Bool { get }
    var avviata: Double { get }
    var scartate: Int { get }
    func avvia() -> String?
    func ferma(_ fatto: @escaping (URL?) -> Void)
}

final class Registratore: Registrazione {
    /// Bit al secondo dei file: 20 Mbit/s col liveview DJI, 50 col flusso IM-TAP (fino a 60 Mbit/s).
    static var bitrate = 20_000_000
    private let coda = DispatchQueue(label: "registratore")
    private var scrittore: AVAssetWriter?
    private var ingresso: AVAssetWriterInputPixelBufferAdaptor?
    private var inizio = -1.0
    private var ultimoPasso = -1
    private var griglia: Int32 = 60      // fps del file, fissati alla prima immagine
    private(set) var file: URL?
    private(set) var avviata = 0.0
    private(set) var scartate = 0
    private var dim = (0, 0)
    private let prefisso: String

    init(prefisso: String = "volo") { self.prefisso = prefisso }

    var attiva: Bool { coda.sync { scrittore != nil } }

    static var cartella: URL {
        FileManager.default.urls(for: .moviesDirectory, in: .userDomainMask)[0].appendingPathComponent("IM-LINK Mac")
    }

    func avvia() -> String? {
        coda.sync {
            guard scrittore == nil else { return nil }
            scartate = 0; avviata = adesso()
            return apri()
        }
    }

    private func apri(_ parte: Int = 0) -> String? {
        do {
            try FileManager.default.createDirectory(at: Self.cartella, withIntermediateDirectories: true)
            let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd_HH-mm-ss"
            let base = "\(prefisso)_\(f.string(from: Date()))"
            var u = Self.cartella.appendingPathComponent(base + ".mp4")
            var n = 2
            while FileManager.default.fileExists(atPath: u.path) {
                u = Self.cartella.appendingPathComponent("\(base)_\(n).mp4"); n += 1
            }
            let w = try AVAssetWriter(outputURL: u, fileType: .mp4)
            w.movieFragmentInterval = CMTime(value: 1, timescale: 1)
            file = u; scrittore = w; ingresso = nil
            inizio = -1; ultimoPasso = -1
            return nil
        } catch {
            return error.localizedDescription
        }
    }

    /// Cambio di formato durante la registrazione: chiudo il file e ne apro uno nuovo.
    private func ricomincia() {
        guard let w = scrittore, let a = ingresso else { return }
        a.assetWriterInput.markAsFinished()
        w.endSession(atSourceTime: CMTime(value: CMTimeValue(ultimoPasso + 1), timescale: griglia))
        w.finishWriting {}
        scrittore = nil; ingresso = nil
        _ = apri()
    }

    /// Chiamata dal thread di decodifica per ogni immagine: non blocca mai.
    func aggiungi(_ pb: CVPixelBuffer, _ t: Double) {
        coda.async { [self] in
            guard scrittore != nil else { return }
            let d = (CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb))
            if ingresso != nil && d != dim { ricomincia() }
            guard let w = scrittore else { return }
            if ingresso == nil {
                // Il primo mezzo secondo di video serve a misurare la velocità della sorgente.
                guard let f = Cadenza.fps else { return }
                dim = d
                griglia = f
                FileHandle.standardError.write("\(prefisso): file a \(f) fps\n".data(using: .utf8)!)
                let imp: [String: Any] = [
                    AVVideoCodecKey: AVVideoCodecType.h264,
                    AVVideoWidthKey: CVPixelBufferGetWidth(pb),
                    AVVideoHeightKey: CVPixelBufferGetHeight(pb),
                    AVVideoColorPropertiesKey: [
                        AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                        AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                        AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2,
                    ],
                    AVVideoCompressionPropertiesKey: [
                        AVVideoAverageBitRateKey: Registratore.bitrate,  // liveview ~9 Mbit/s → 20; IM-TAP fino a 60 → 50
                        AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel,
                        AVVideoExpectedSourceFrameRateKey: griglia,
                        AVVideoMaxKeyFrameIntervalKey: griglia,        // un fotogramma chiave al secondo
                        AVVideoAllowFrameReorderingKey: false,
                    ] as [String: Any],
                ]
                let i = AVAssetWriterInput(mediaType: .video, outputSettings: imp)
                i.expectsMediaDataInRealTime = true
                guard w.canAdd(i) else { return chiudi() }
                w.add(i)
                ingresso = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: i, sourcePixelBufferAttributes: nil)
                guard w.startWriting() else { return chiudi() }
                w.startSession(atSourceTime: .zero)
                inizio = t
            }
            guard let a = ingresso, a.assetWriterInput.isReadyForMoreMediaData else { scartate += 1; return }
            // Tempi sulla griglia della sorgente (50 o 60 fps), ma le pause vere restano pause.
            var passo = Int(((t - inizio) * Double(griglia)).rounded())
            if passo <= ultimoPasso { passo = ultimoPasso + 1 }
            ultimoPasso = passo
            if !a.append(pb, withPresentationTime: CMTime(value: CMTimeValue(passo), timescale: griglia)) { scartate += 1 }
        }
    }

    /// Chiude il file. `fatto` arriva sul thread principale.
    func ferma(_ fatto: @escaping (URL?) -> Void) {
        coda.async { [self] in
            guard let w = scrittore else { return DispatchQueue.main.async { fatto(nil) } }
            let u = file
            scrittore = nil
            if ingresso == nil || w.status != .writing {     // nessuna immagine: niente file vuoto
                w.cancelWriting()
                if let u = u { try? FileManager.default.removeItem(at: u) }
                ingresso = nil
                return DispatchQueue.main.async { fatto(nil) }
            }
            ingresso!.assetWriterInput.markAsFinished()
            ingresso = nil
            w.endSession(atSourceTime: CMTime(value: CMTimeValue(ultimoPasso + 1), timescale: griglia))
            w.finishWriting { DispatchQueue.main.async { fatto(u) } }
        }
    }

    private func chiudi() {
        NSLog("registrazione interrotta: %@", scrittore?.error.map { "\($0)" } ?? "encoder non disponibile")
        scrittore?.cancelWriting(); scrittore = nil; ingresso = nil
    }
}
