// Replay: l'uscita viene compressa di continuo (encoder hardware) e gli ultimi 30 s restano in memoria
// (~75 MB). Col tasto S si salvano in un MP4 senza ricomprimere.
import AVFoundation
import VideoToolbox

final class Replay {
    static let secondi = 30.0
    private let coda = DispatchQueue(label: "replay")
    private var sessione: VTCompressionSession?
    private var dim = (0, 0)
    private var pezzi: [CMSampleBuffer] = []
    private var t0 = -1.0
    private var ultimoPasso = -1
    private var griglia: Int32 = 60      // fps della sorgente (Cadenza), fissati all'apertura

    func aggiungi(_ pb: CVPixelBuffer, _ t: Double) {
        coda.async { [self] in
            let d = (CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb))
            if sessione == nil || d != dim {
                guard Cadenza.fps != nil else { return }   // prima si misura la velocità della sorgente
                apri(d); if sessione == nil { return }
            }
            var passo = Int(((t - t0) * Double(griglia)).rounded())
            if passo <= ultimoPasso { passo = ultimoPasso + 1 }
            ultimoPasso = passo
            VTCompressionSessionEncodeFrame(sessione!, imageBuffer: pb, presentationTimeStamp: CMTime(value: CMTimeValue(passo), timescale: griglia),
                                            duration: .invalid, frameProperties: nil, infoFlagsOut: nil) { [weak self] st, _, sb in
                guard st == noErr, let sb = sb, let self = self else { return }
                self.coda.async { self.tieni(sb) }
            }
        }
    }

    func svuota() { coda.async { [self] in chiudi() } }

    private func chiudi() {
        if let s = sessione { VTCompressionSessionInvalidate(s) }
        sessione = nil; pezzi.removeAll(); t0 = -1; ultimoPasso = -1
    }

    private func apri(_ d: (Int, Int)) {
        chiudi()
        var s: VTCompressionSession?
        guard VTCompressionSessionCreate(allocator: nil, width: Int32(d.0), height: Int32(d.1), codecType: kCMVideoCodecType_H264,
                                         encoderSpecification: nil, imageBufferAttributes: nil, compressedDataAllocator: nil,
                                         outputCallback: nil, refcon: nil, compressionSessionOut: &s) == noErr, let s = s else { return }
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_RealTime, value: kCFBooleanTrue)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_AllowFrameReordering, value: kCFBooleanFalse)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_ProfileLevel, value: kVTProfileLevel_H264_High_AutoLevel)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_AverageBitRate, value: Registratore.bitrate as CFNumber)
        griglia = Cadenza.fps ?? 60
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_MaxKeyFrameInterval, value: griglia as CFNumber)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_ExpectedFrameRate, value: griglia as CFNumber)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_ColorPrimaries, value: kCVImageBufferColorPrimaries_ITU_R_709_2)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_TransferFunction, value: kCVImageBufferTransferFunction_ITU_R_709_2)
        VTSessionSetProperty(s, key: kVTCompressionPropertyKey_YCbCrMatrix, value: kCVImageBufferYCbCrMatrix_ITU_R_709_2)
        VTCompressionSessionPrepareToEncodeFrames(s)
        sessione = s; dim = d; t0 = adesso()
    }

    static func chiave(_ sb: CMSampleBuffer) -> Bool {
        guard let a = CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false) as? [[CFString: Any]],
              let p = a.first else { return true }
        return !(p[kCMSampleAttachmentKey_NotSync] as? Bool ?? false)
    }

    private func tieni(_ sb: CMSampleBuffer) {
        pezzi.append(sb)
        let fine = CMSampleBufferGetPresentationTimeStamp(sb).seconds
        // Tolgo i pezzi vecchi, ma l'elenco deve sempre partire da un fotogramma chiave.
        while let i = pezzi.dropFirst().firstIndex(where: Replay.chiave),
              fine - CMSampleBufferGetPresentationTimeStamp(pezzi[i]).seconds >= Replay.secondi {
            pezzi.removeFirst(i)
        }
    }

    var durata: Double {
        coda.sync {
            guard let a = pezzi.first, let b = pezzi.last else { return 0 }
            return CMSampleBufferGetPresentationTimeStamp(b).seconds - CMSampleBufferGetPresentationTimeStamp(a).seconds
        }
    }

    /// Gli ultimi `sec` secondi, a partire da un fotogramma chiave (per il rallentatore).
    func ultimi(_ sec: Double) -> [CMSampleBuffer] {
        coda.sync {
            guard let ultimo = pezzi.last else { return [] }
            let fine = CMSampleBufferGetPresentationTimeStamp(ultimo).seconds
            var i = 0
            for (k, sb) in pezzi.enumerated() where Replay.chiave(sb) {
                if fine - CMSampleBufferGetPresentationTimeStamp(sb).seconds >= sec { i = k } else { break }
            }
            return Array(pezzi[i...])
        }
    }

    /// Salva gli ultimi 30 s. `fatto` arriva sul thread principale con il file o un errore.
    func salva(_ fatto: @escaping (URL?, String?) -> Void) {
        coda.async { [self] in
            let copia = pezzi
            guard let primo = copia.first, Replay.chiave(primo), let fmt = CMSampleBufferGetFormatDescription(primo) else {
                return DispatchQueue.main.async { fatto(nil, "Nothing to save yet: no output video.") }
            }
            DispatchQueue.global(qos: .utility).async {
                do {
                    try FileManager.default.createDirectory(at: Registratore.cartella, withIntermediateDirectories: true)
                    let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd_HH-mm-ss"
                    let u = Registratore.cartella.appendingPathComponent("replay_\(f.string(from: Date())).mp4")
                    let w = try AVAssetWriter(outputURL: u, fileType: .mp4)
                    let i = AVAssetWriterInput(mediaType: .video, outputSettings: nil, sourceFormatHint: fmt)
                    w.add(i)
                    w.startWriting()
                    let inizio = CMSampleBufferGetPresentationTimeStamp(primo)
                    w.startSession(atSourceTime: inizio)
                    for sb in copia {
                        while !i.isReadyForMoreMediaData { usleep(2000) }
                        i.append(sb)
                    }
                    i.markAsFinished()
                    let gruppo = DispatchGroup(); gruppo.enter()
                    w.finishWriting { gruppo.leave() }
                    gruppo.wait()
                    DispatchQueue.main.async { w.status == .completed ? fatto(u, nil) : fatto(nil, w.error?.localizedDescription ?? "errore") }
                } catch {
                    DispatchQueue.main.async { fatto(nil, error.localizedDescription) }
                }
            }
        }
    }
}
