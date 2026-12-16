// Replay al rallentatore (tasto M): gli ultimi 10 s dell'uscita, presi dalla memoria del replay,
// decodificati un fotogramma alla volta e mostrati più lenti. Si vedono solo i fotogrammi che
// arrivano davvero: a 100 fps rallentato 4× sono 25 fps fluidi, a 60 fps rallentato 2× sono 30.
import CoreMedia
import VideoToolbox

final class Rallenty {
    static let secondi = 10.0
    private let lucchetto = NSLock()
    private var _attivo = false, _ferma = false
    var attivo: Bool { lucchetto.lock(); defer { lucchetto.unlock() }; return _attivo }
    func ferma() { lucchetto.lock(); _ferma = true; lucchetto.unlock() }
    private var fermato: Bool { lucchetto.lock(); defer { lucchetto.unlock() }; return _ferma }

    /// Quante volte più lento: si punta a circa 25 fps mostrati, mai meno di 2×.
    static func fattore(_ fps: Double) -> Double { max(2, (fps / 25).rounded()) }

    /// `mostra` riceve ogni immagine (BGRA) dal thread del rallentatore; `fine` arriva sul thread principale.
    func avvia(_ pezzi: [CMSampleBuffer], fattore: Double, mostra: @escaping (CVPixelBuffer) -> Void, fine: @escaping (Int) -> Void) {
        guard let primo = pezzi.first, let fmt = CMSampleBufferGetFormatDescription(primo) else { return fine(0) }
        lucchetto.lock(); _attivo = true; _ferma = false; lucchetto.unlock()
        Thread.detachNewThread { [self] in
            var mostrate = 0
            defer {
                lucchetto.lock(); _attivo = false; lucchetto.unlock()
                DispatchQueue.main.async { fine(mostrate) }
            }
            let attr: [String: Any] = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
                                       kCVPixelBufferIOSurfacePropertiesKey as String: [:],
                                       kCVPixelBufferMetalCompatibilityKey as String: true]
            var s: VTDecompressionSession?
            guard VTDecompressionSessionCreate(allocator: nil, formatDescription: fmt, decoderSpecification: nil,
                                               imageBufferAttributes: attr as CFDictionary, outputCallback: nil,
                                               decompressionSessionOut: &s) == noErr, let s = s else { return }
            defer { VTDecompressionSessionInvalidate(s) }
            let t0 = CMSampleBufferGetPresentationTimeStamp(primo).seconds
            let inizio = adesso()
            for sb in pezzi {
                if fermato { break }
                var img: CVPixelBuffer?
                // senza riordino dei fotogrammi (vedi Replay): la decodifica è sincrona e in ordine
                VTDecompressionSessionDecodeFrame(s, sampleBuffer: sb, flags: [], infoFlagsOut: nil) { st, _, pb, _, _ in
                    if st == noErr { img = pb }
                }
                guard let pb = img else { continue }
                let quando = inizio + (CMSampleBufferGetPresentationTimeStamp(sb).seconds - t0) * fattore
                let attesa = quando - adesso()
                if attesa > 0 { Thread.sleep(forTimeInterval: attesa) }
                if fermato { break }
                mostra(pb); mostrate += 1
            }
        }
    }
}
