// Audio della diretta: microfono + musica, mescolati a 48 kHz stereo. Senza sorgenti dà silenzio
// (YouTube vuole sempre una traccia audio). Il microfono si accende solo durante la diretta.
import AVFoundation

struct ImpAudio: Equatable {
    var mic = ""              // uniqueID; vuoto = spento
    var micVol = 1.0          // 0…2
    var musica = ""           // file; vuoto = spenta
    var musicaVol = 0.3       // 0…1
}

final class Audio: NSObject, AVCaptureAudioDataOutputSampleBufferDelegate {
    static let blocco = 1024
    private var imp = ImpAudio()
    private var sessione: AVCaptureSession?
    private let codaMic = DispatchQueue(label: "microfono")
    private let codaAvvio = DispatchQueue(label: "microfono.avvio")
    private let lucchetto = NSLock()
    private var fifo: [Float] = []           // microfono, mono; protetto da lucchetto
    private var micPronto = false
    private var lettore: AVAssetReader?, traccia: AVAssetReaderTrackOutput?
    private var musica: [Float] = []         // stereo alternato
    private var musicaGuasta = false
    private var fase = 0.0
    var provaMic = false                     // solo prove: un fischio a 440 Hz al posto del microfono
    private(set) var picco: Float = 0
    var errore: ((String) -> Void)?

    /// Microfoni collegati: (id, nome).
    static func microfoni() -> [(String, String)] {
        AVCaptureDevice.DiscoverySession(deviceTypes: [.builtInMicrophone, .externalUnknown], mediaType: .audio, position: .unspecified)
            .devices.map { ($0.uniqueID, $0.localizedName) }
    }

    func aggiorna(_ n: ImpAudio) {
        let p = imp
        imp = n
        if n.mic != p.mic { apriMic(n.mic) }
        if n.musica != p.musica { lettore?.cancelReading(); lettore = nil; traccia = nil; musica = []; musicaGuasta = false }
    }

    func ferma() { aggiorna(ImpAudio()); picco = 0 }

    private func apriMic(_ id: String) {
        let vecchia = sessione; sessione = nil
        codaAvvio.async { vecchia?.stopRunning() }
        lucchetto.lock(); fifo = []; micPronto = false; lucchetto.unlock()
        guard !id.isEmpty else { return }
        guard let d = AVCaptureDevice(uniqueID: id), let i = try? AVCaptureDeviceInput(device: d) else { errore?("Microphone not available"); return }
        let s = AVCaptureSession(), o = AVCaptureAudioDataOutput()
        o.audioSettings = [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: 48000, AVNumberOfChannelsKey: 1,
                           AVLinearPCMBitDepthKey: 32, AVLinearPCMIsFloatKey: true, AVLinearPCMIsNonInterleaved: false]
        o.setSampleBufferDelegate(self, queue: codaMic)
        guard s.canAddInput(i), s.canAddOutput(o) else { errore?("Microphone not available"); return }
        s.addInput(i); s.addOutput(o)
        sessione = s
        codaAvvio.async { s.startRunning() }
    }

    private static func campioni(_ sb: CMSampleBuffer) -> [Float] {
        guard let b = CMSampleBufferGetDataBuffer(sb) else { return [] }
        let n = CMBlockBufferGetDataLength(b)
        var f = [Float](repeating: 0, count: n / 4)
        CMBlockBufferCopyDataBytes(b, atOffset: 0, dataLength: n / 4 * 4, destination: &f)
        return f
    }

    func captureOutput(_ o: AVCaptureOutput, didOutput sb: CMSampleBuffer, from c: AVCaptureConnection) {
        let f = Audio.campioni(sb)
        lucchetto.lock()
        fifo.append(contentsOf: f)
        if fifo.count > 12000 { fifo.removeFirst(fifo.count - 2880) }   // oltre 0,25 s di arretrato: torno a 60 ms
        lucchetto.unlock()
    }

    private func microfono() -> [Float] {
        let n = Audio.blocco
        if provaMic {
            return (0..<n).map { _ in fase += 2 * .pi * 440 / 48000; return Float(sin(fase) * 0.3) }
        }
        lucchetto.lock(); defer { lucchetto.unlock() }
        if !micPronto { if fifo.count < 2880 { return [] }; micPronto = true }
        guard fifo.count >= n else { micPronto = false; return [] }
        let r = Array(fifo[0..<n]); fifo.removeFirst(n)
        return r
    }

    private func apriMusica() -> Bool {
        let a = AVURLAsset(url: URL(fileURLWithPath: imp.musica))
        guard let t = a.tracks(withMediaType: .audio).first, let l = try? AVAssetReader(asset: a) else { return false }
        let o = AVAssetReaderTrackOutput(track: t, outputSettings: [
            AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: 48000, AVNumberOfChannelsKey: 2,
            AVLinearPCMBitDepthKey: 32, AVLinearPCMIsFloatKey: true, AVLinearPCMIsNonInterleaved: false])
        guard l.canAdd(o) else { return false }
        l.add(o)
        guard l.startReading() else { return false }
        lettore = l; traccia = o
        return true
    }

    private func brano() -> [Float] {
        let n = Audio.blocco * 2
        guard !imp.musica.isEmpty, !musicaGuasta else { return [] }
        var riavvii = 0
        while musica.count < n {
            if traccia == nil {
                riavvii += 1
                if riavvii > 2 || !apriMusica() {
                    musicaGuasta = true; errore?("Cannot play this audio file"); return []
                }
            }
            if let sb = traccia?.copyNextSampleBuffer() { musica.append(contentsOf: Audio.campioni(sb)); riavvii = 0 }
            else { traccia = nil; lettore = nil }                        // finita: ricomincia
        }
        let r = Array(musica[0..<n]); musica.removeFirst(n)
        return r
    }

    /// Il prossimo blocco di 1024 campioni: (sinistra, destra).
    func prossimo() -> ([Float], [Float]) {
        let n = Audio.blocco
        var s = [Float](repeating: 0, count: n), d = s
        let m = microfono(), b = brano()
        let gm = Float(imp.micVol), gb = Float(imp.musicaVol)
        var p: Float = 0
        for k in 0..<n {
            var x: Float = 0, y: Float = 0
            if !m.isEmpty { x = m[k] * gm; y = x }
            if !b.isEmpty { x += b[2 * k] * gb; y += b[2 * k + 1] * gb }
            // oltre 0,8 si comprime dolcemente invece di gracchiare
            if abs(x) > 0.8 { x = (x < 0 ? -1 : 1) * (0.8 + 0.2 * tanh((abs(x) - 0.8) / 0.2)) }
            if abs(y) > 0.8 { y = (y < 0 ? -1 : 1) * (0.8 + 0.2 * tanh((abs(y) - 0.8) / 0.2)) }
            s[k] = x; d[k] = y
            p = max(p, abs(x), abs(y))
        }
        picco = max(p, picco * 0.9)
        return (s, d)
    }
}
