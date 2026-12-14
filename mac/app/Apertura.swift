// Animazione d'apertura: appare il logo, arriva "IM-LINK Mac", poi il logo va al suo posto nella schermata d'attesa. Se arriva il video si interrompe subito.
import AppKit

final class Apertura: NSView {
    static let durata = 2.8
    private weak var logoVero: NSView?, titoloVero: NSView?
    private let immagine: CGImage?
    private var timer: Timer?, inizio = 0.0
    private var finita: () -> Void = {}
    private let giallo = NSColor(red: 0xfe / 255, green: 0xd4 / 255, blue: 0x01 / 255, alpha: 1)

    init(logo: NSView?, titolo: NSView?, immagine: NSImage?) {
        logoVero = logo; titoloVero = titolo
        var r = NSRect(x: 0, y: 0, width: 600, height: 600)
        self.immagine = immagine?.cgImage(forProposedRect: &r, context: nil, hints: nil)
        super.init(frame: .zero)
    }
    required init?(coder: NSCoder) { fatalError() }
    override func hitTest(_ p: NSPoint) -> NSView? { nil }

    func avvia(_ f: @escaping () -> Void) {
        finita = f; inizio = adesso()
        let t = Timer(timeInterval: 1.0 / 60, repeats: true) { [weak self] _ in
            guard let s = self else { return }
            if adesso() - s.inizio >= Apertura.durata { s.fine() } else { s.needsDisplay = true }
        }
        RunLoop.main.add(t, forMode: .common); timer = t
    }

    func fine() {
        guard let t = timer else { return }
        t.invalidate(); timer = nil
        removeFromSuperview()
        finita()
    }

    override func draw(_ r: NSRect) {
        guard let c = NSGraphicsContext.current?.cgContext, let l = logoVero, let t = titoloVero else { return }
        disegna(c, adesso() - inizio, bounds, convert(l.bounds, from: l), convert(t.bounds, from: t))
    }

    private func dolce(_ t: Double, _ da: Double, _ a: Double) -> Double {
        let x = min(1, max(0, (t - da) / (a - da)))
        return x * x * (3 - 2 * x)
    }

    /// logo e titolo: i rettangoli dove devono arrivare alla fine.
    private func disegna(_ c: CGContext, _ t: Double, _ q: CGRect, _ logo: CGRect, _ titolo: CGRect) {
        let raggio = min(q.width, q.height) * 0.18
        let va = dolce(t, 2.0, Apertura.durata)                         // 0 = al centro, 1 = al suo posto
        func fra(_ a: Double, _ b: Double) -> Double { a + (b - a) * va }
        let x = fra(q.midX, logo.midX)
        let y = fra(q.minY + q.height * 0.56, logo.midY)
        let r = fra(raggio * (0.85 + 0.15 * dolce(t, 0, 1.4)), logo.width / 2)

        // logo
        c.saveGState()
        c.setAlpha(dolce(t, 0.1, 0.8))
        let cerchio = CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r)
        c.addEllipse(in: cerchio); c.clip()
        c.setFillColor(NSColor.black.cgColor); c.fill(cerchio)
        c.interpolationQuality = .high
        if let i = immagine { c.draw(i, in: cerchio) }
        c.restoreGState()

        // IM-LINK, poi Mac
        let a1 = dolce(t, 0.8, 1.2), a2 = dolce(t, 1.3, 1.7)
        guard a1 > 0 else { return }
        let grande = max(1, min(q.width / 420, q.height / 420, 1.6)), s = fra(grande, 1)
        func testo(_ p: String, _ k: NSColor) -> NSAttributedString {
            NSAttributedString(string: p, attributes: [.font: NSFont.systemFont(ofSize: 34 * s, weight: .heavy), .foregroundColor: k])
        }
        let uno = testo("IM-LINK", giallo), due = testo(" Mac", .white)
        let l1 = uno.size().width, l2 = due.size().width, h = uno.size().height
        let tx = fra(q.midX, titolo.midX) - Double(l1 + l2 * a2) * 0.5
        let ty = fra(q.minY + q.height * 0.56 - raggio * 1.5, titolo.midY) - Double(h) * 0.5
        c.saveGState(); c.setAlpha(a1)
        uno.draw(at: NSPoint(x: tx, y: ty - 18 * (1 - a1)))
        c.setAlpha(a2)
        due.draw(at: NSPoint(x: tx + l1 + 40 * (1 - a2), y: ty))
        c.restoreGState()
    }
}
