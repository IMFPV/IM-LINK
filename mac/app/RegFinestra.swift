// Registrazione della finestra intera (video + pannello), 30 fps. Legge solo la propria finestra.
import AppKit
import CoreVideo

final class RegFinestra {
    let reg = Registratore(prefisso: "finestra")
    private let coda = DispatchQueue(label: "finestra", qos: .userInitiated)
    private var timer: DispatchSourceTimer?
    private var pool: CVPixelBufferPool?
    private var dim = (0, 0)
    private var id: CGWindowID = 0

    func avvia(_ w: NSWindow) -> String? {
        id = CGWindowID(w.windowNumber)
        // Misura decisa all'avvio: se poi la finestra cambia, l'immagine si adatta con bande nere.
        guard let prima = scatta() else { return "The window cannot be captured." }
        dim = (prima.width & ~1, prima.height & ~1)
        let a: [String: Any] = [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: dim.0, kCVPixelBufferHeightKey as String: dim.1,
            kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
        ]
        pool = nil
        CVPixelBufferPoolCreate(nil, nil, a as CFDictionary, &pool)
        if let e = reg.avvia() { return e }
        let t = DispatchSource.makeTimerSource(queue: coda)
        t.schedule(deadline: .now(), repeating: 1.0 / 30, leeway: .milliseconds(2))
        t.setEventHandler { [unowned self] in self.passo() }
        timer = t; t.resume()
        return nil
    }

    func ferma() { timer?.cancel(); timer = nil; coda.sync {} }

    private func scatta() -> CGImage? {
        CGWindowListCreateImage(.null, .optionIncludingWindow, id, [.boundsIgnoreFraming, .bestResolution])
    }

    private func passo() {
        autoreleasepool {
            let t = adesso()
            var o: CVPixelBuffer?
            guard let im = scatta(), let p = pool, CVPixelBufferPoolCreatePixelBuffer(nil, p, &o) == kCVReturnSuccess, let pb = o else { return }
            CVPixelBufferLockBaseAddress(pb, [])
            if let c = CGContext(data: CVPixelBufferGetBaseAddress(pb), width: dim.0, height: dim.1, bitsPerComponent: 8,
                                 bytesPerRow: CVPixelBufferGetBytesPerRow(pb), space: CGColorSpace(name: CGColorSpace.itur_709)!,
                                 bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue) {
                let (W, H) = (CGFloat(dim.0), CGFloat(dim.1))
                c.setFillColor(CGColor(red: 0, green: 0, blue: 0, alpha: 1)); c.fill(CGRect(x: 0, y: 0, width: W, height: H))
                var r = CGRect(x: 0, y: 0, width: W, height: H)
                if abs(im.width - dim.0) > 1 || abs(im.height - dim.1) > 1 {
                    let k = min(W / CGFloat(im.width), H / CGFloat(im.height))
                    let (w, h) = (CGFloat(im.width) * k, CGFloat(im.height) * k)
                    r = CGRect(x: (W - w) / 2, y: (H - h) / 2, width: w, height: h)
                }
                c.draw(im, in: r)
            }
            CVPixelBufferUnlockBaseAddress(pb, [])
            reg.aggiungi(pb, t)
        }
    }
}
