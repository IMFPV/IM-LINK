// Schermata d'attesa: goggles e Mac disegnati, collegati dal Wi-Fi o dal cavo.
// Il disegno dipende solo dal tempo; il timer gira solo quando la schermata si vede, mai durante il video.
import AppKit

final class Animazione: NSView {
    enum Modo { case cerca, wifi, cavo }       // cerca = nessun collegamento: mostra i due modi a turno
    static let largo = 440.0, alto = 170.0
    var modo = Modo.cerca
    private var timer: Timer?, inizio = 0.0
    private let giallo = NSColor(red: 0xfe / 255, green: 0xd4 / 255, blue: 0x01 / 255, alpha: 1)

    var accesa = false {
        didSet {
            guard accesa != oldValue else { return }
            timer?.invalidate(); timer = nil
            guard accesa else { return }
            inizio = adesso()
            let t = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
                guard let s = self, s.window?.occlusionState.contains(.visible) == true else { return }
                s.needsDisplay = true
            }
            RunLoop.main.add(t, forMode: .common); timer = t
        }
    }

    override func draw(_ r: NSRect) {
        guard let c = NSGraphicsContext.current?.cgContext else { return }
        let k = min(bounds.width / Animazione.largo, bounds.height / Animazione.alto)
        c.translateBy(x: (bounds.width - Animazione.largo * k) / 2, y: (bounds.height - Animazione.alto * k) / 2)
        c.scaleBy(x: k, y: k)
        disegna(c, adesso() - inizio)
    }

    private func dolce(_ t: Double, _ da: Double, _ a: Double) -> Double {
        let x = min(1, max(0, (t - da) / (a - da)))
        return x * x * (3 - 2 * x)
    }

    private func disegna(_ c: CGContext, _ t: Double) {
        let entra = dolce(t, 0, 0.9)
        // ogni modo dura 5 s: si collega, arriva il video, svanisce
        let ciclo = 5.0
        let tl = max(0, t - 0.7)
        var u = tl, cavo = modo == .cavo, vis = dolce(u, 0, 0.4), video = 0.0
        if modo == .cerca {
            cavo = Int(tl / ciclo) % 2 == 1
            u = tl.truncatingRemainder(dividingBy: ciclo)
            vis = dolce(u, 0, 0.4) * (1 - dolce(u, 4.5, 5))
            video = dolce(u, 1.5, 2.1) * (1 - dolce(u, 4.4, 4.9))
        }
        c.saveGState(); c.setAlpha(entra)
        c.saveGState(); c.translateBy(x: 95 - 40 * (1 - entra), y: 88); goggles(c, t); c.restoreGState()
        c.saveGState(); c.translateBy(x: 345 + 40 * (1 - entra), y: 0); mac(c, t, video); c.restoreGState()
        let grigio = NSColor(white: 0.55, alpha: 1)
        scritta("Goggles", 95, grigio); scritta("Mac", 345, grigio)
        c.setAlpha(entra * vis)
        if cavo { ilCavo(c, u) } else { wifi(c, u) }
        scritta(cavo ? "USB-C cable" : "Wi-Fi", 223, giallo)
        c.restoreGState()
    }

    private func scritta(_ s: String, _ x: Double, _ colore: NSColor) {
        let a = NSAttributedString(string: s, attributes: [.font: NSFont.systemFont(ofSize: 12, weight: .semibold), .foregroundColor: colore])
        a.draw(at: NSPoint(x: x - a.size().width / 2, y: 8))
    }

    private func goggles(_ c: CGContext, _ t: Double) {
        c.setLineJoin(.round); c.setLineCap(.round)
        // antenne ai lati
        for x in [-74.0, 66.0] {
            let p = CGPath(roundedRect: CGRect(x: x, y: -12, width: 8, height: 30), cornerWidth: 4, cornerHeight: 4, transform: nil)
            c.addPath(p); c.setFillColor(NSColor(white: 0.2, alpha: 1).cgColor); c.setStrokeColor(NSColor(white: 0.75, alpha: 1).cgColor)
            c.setLineWidth(1.6); c.drawPath(using: .fillStroke)
        }
        func corpo() -> CGPath {
            let p = CGMutablePath()
            func q(_ x: Double, _ y: Double) -> CGPoint { CGPoint(x: x, y: y) }
            p.move(to: q(-54, 29))
            p.addCurve(to: q(54, 29), control1: q(-25, 36), control2: q(25, 36))
            p.addCurve(to: q(67, -2), control1: q(65, 27), control2: q(68, 14))
            p.addCurve(to: q(40, -33), control1: q(66, -24), control2: q(57, -34))
            p.addCurve(to: q(0, -20), control1: q(18, -32), control2: q(16, -20))
            p.addCurve(to: q(-40, -33), control1: q(-16, -20), control2: q(-18, -32))
            p.addCurve(to: q(-67, -2), control1: q(-57, -34), control2: q(-66, -24))
            p.addCurve(to: q(-54, 29), control1: q(-68, 14), control2: q(-65, 27))
            p.closeSubpath()
            return p
        }
        c.addPath(corpo()); c.setFillColor(NSColor(white: 0.2, alpha: 1).cgColor); c.setStrokeColor(NSColor(white: 0.92, alpha: 1).cgColor)
        c.setLineWidth(2.4); c.drawPath(using: .fillStroke)
        var m = CGAffineTransform(translationX: 0, y: 1).scaledBy(x: 0.84, y: 0.76)
        c.addPath(corpo().copy(using: &m)!); c.setFillColor(NSColor(white: 0.07, alpha: 1).cgColor); c.fillPath()
        for x in [-26.0, 26.0] {                                   // telecamere frontali
            c.setFillColor(NSColor(white: 0.16, alpha: 1).cgColor); c.fillEllipse(in: CGRect(x: x - 9, y: -9, width: 18, height: 18))
            c.setStrokeColor(NSColor(white: 0.6, alpha: 1).cgColor); c.setLineWidth(1.4); c.strokeEllipse(in: CGRect(x: x - 9, y: -9, width: 18, height: 18))
            c.setFillColor(giallo.withAlphaComponent(0.65 + 0.35 * sin(t * 2.5)).cgColor); c.fillEllipse(in: CGRect(x: x - 3, y: -3, width: 6, height: 6))
        }
    }

    private func mac(_ c: CGContext, _ t: Double, _ video: Double) {
        let fuori = CGRect(x: -58, y: 60, width: 116, height: 78), dentro = fuori.insetBy(dx: 5, dy: 5)
        c.addPath(CGPath(roundedRect: fuori, cornerWidth: 7, cornerHeight: 7, transform: nil))
        c.setFillColor(NSColor(white: 0.16, alpha: 1).cgColor); c.setStrokeColor(NSColor(white: 0.92, alpha: 1).cgColor)
        c.setLineWidth(2.4); c.drawPath(using: .fillStroke)
        c.saveGState()
        c.addPath(CGPath(roundedRect: dentro, cornerWidth: 3, cornerHeight: 3, transform: nil)); c.clip()
        c.setFillColor(NSColor(white: 0.04, alpha: 1).cgColor); c.fill(dentro)
        if video < 1 {                                              // in attesa: tre puntini
            for k in 0..<3 {
                let a = (0.25 + 0.6 * max(0, sin(t * 4 - Double(k) * 0.9))) * (1 - video)
                c.setFillColor(NSColor(white: 1, alpha: a).cgColor)
                c.fillEllipse(in: CGRect(x: Double(k - 1) * 13 - 2.5, y: dentro.midY - 2.5, width: 5, height: 5))
            }
        }
        if video > 0 { volo(c, dentro, t, video) }
        c.restoreGState()
        let b = CGMutablePath()
        b.move(to: CGPoint(x: -74, y: 59)); b.addLine(to: CGPoint(x: 74, y: 59))
        b.addCurve(to: CGPoint(x: 64, y: 50), control1: CGPoint(x: 74, y: 53), control2: CGPoint(x: 70, y: 50))
        b.addLine(to: CGPoint(x: -64, y: 50))
        b.addCurve(to: CGPoint(x: -74, y: 59), control1: CGPoint(x: -70, y: 50), control2: CGPoint(x: -74, y: 53))
        c.addPath(b); c.setFillColor(NSColor(white: 0.2, alpha: 1).cgColor); c.drawPath(using: .fillStroke)
        c.addPath(CGPath(roundedRect: CGRect(x: -13, y: 56, width: 26, height: 3), cornerWidth: 1.5, cornerHeight: 1.5, transform: nil))
        c.setFillColor(NSColor(white: 0.92, alpha: 1).cgColor); c.fillPath()
    }

    /// Il volo sullo schermo del Mac: orizzonte che si inclina, terreno che scorre, porte da attraversare.
    private func volo(_ c: CGContext, _ q: CGRect, _ t: Double, _ alfa: Double) {
        c.saveGState()
        c.setAlpha(alfa); c.beginTransparencyLayer(auxiliaryInfo: nil)
        c.setFillColor(NSColor(red: 0.13, green: 0.2, blue: 0.3, alpha: 1).cgColor); c.fill(q)
        c.translateBy(x: q.midX, y: q.midY + 4 * sin(t * 1.1)); c.rotate(by: 0.22 * sin(t * 1.4))
        c.setFillColor(NSColor(red: 0.1, green: 0.12, blue: 0.1, alpha: 1).cgColor); c.fill(CGRect(x: -120, y: -120, width: 240, height: 120))
        c.setStrokeColor(giallo.withAlphaComponent(0.45).cgColor); c.setLineWidth(0.8)
        for k in -6...6 { c.move(to: .zero); c.addLine(to: CGPoint(x: Double(k) * 40, y: -70)) }
        for k in 0..<6 {
            let z = (Double(k) + 1 - (t * 1.6).truncatingRemainder(dividingBy: 1))
            let y = -14 / max(0.12, z)
            c.move(to: CGPoint(x: -140, y: y)); c.addLine(to: CGPoint(x: 140, y: y))
        }
        c.strokePath()
        c.setStrokeColor(NSColor(white: 1, alpha: 0.8).cgColor); c.setLineWidth(1)
        c.move(to: CGPoint(x: -140, y: 0)); c.addLine(to: CGPoint(x: 140, y: 0)); c.strokePath()
        // porta che si avvicina
        let z = 1 - (t / 1.5).truncatingRemainder(dividingBy: 1)
        let l = 6 / max(0.06, z)
        c.setStrokeColor(giallo.withAlphaComponent(min(1, (1 - z) * 2)).cgColor); c.setLineWidth(max(1, l * 0.12))
        c.stroke(CGRect(x: -l, y: -l * 0.7, width: l * 2, height: l * 1.7))
        c.endTransparencyLayer(); c.restoreGState()
    }

    private func wifi(_ c: CGContext, _ u: Double) {
        let x = 223.0, y = 84.0
        c.setLineCap(.round); c.setLineWidth(4.5)
        let passo = (u * 1.3).truncatingRemainder(dividingBy: 1) * 4
        c.setFillColor(giallo.cgColor); c.fillEllipse(in: CGRect(x: x - 4, y: y - 4, width: 8, height: 8))
        for k in 0..<3 {
            let a = 0.22 + 0.78 * max(0, 1 - abs(passo - Double(k) - 0.8))
            c.setStrokeColor(giallo.withAlphaComponent(a).cgColor)
            c.addArc(center: CGPoint(x: x, y: y), radius: 14 + 11 * Double(k), startAngle: .pi / 4, endAngle: .pi * 3 / 4, clockwise: false)
            c.strokePath()
        }
        corrono(c, u) { CGPoint(x: 182 + 80 * $0, y: 66) }
    }

    private func ilCavo(_ c: CGContext, _ u: Double) {
        func p(_ s: Double) -> CGPoint {
            let a = CGPoint(x: 174, y: 82), b = CGPoint(x: 222, y: 84), d = CGPoint(x: 212, y: 20), e = CGPoint(x: 262, y: 55)
            let r = 1 - s, ka = r * r * r, kb = 3 * r * r * s, kd = 3 * r * s * s, ke = s * s * s
            let x = a.x * ka + b.x * kb + d.x * kd + e.x * ke
            let y = a.y * ka + b.y * kb + d.y * kd + e.y * ke
            return CGPoint(x: x, y: y)
        }
        let fin = dolce(u, 0.1, 1.2)
        c.setLineCap(.round); c.setLineJoin(.round); c.setLineWidth(4.5); c.setStrokeColor(NSColor(white: 0.85, alpha: 1).cgColor)
        c.move(to: p(0))
        for k in 1...40 { c.addLine(to: p(Double(k) / 40 * fin)) }
        c.strokePath()
        c.setFillColor(giallo.cgColor)
        func spina(_ q: CGPoint) { c.addPath(CGPath(roundedRect: CGRect(x: q.x - 7, y: q.y - 4.5, width: 14, height: 9), cornerWidth: 2.5, cornerHeight: 2.5, transform: nil)); c.fillPath() }
        spina(p(0)); spina(p(fin))
        if u > 1.2 { corrono(c, u, p) }
    }

    /// Tre puntini gialli che vanno dai goggles al Mac.
    private func corrono(_ c: CGContext, _ u: Double, _ p: (Double) -> CGPoint) {
        for k in 0..<3 {
            let s = (u * 0.6 + Double(k) / 3).truncatingRemainder(dividingBy: 1)
            let q = p(s)
            c.setFillColor(NSColor.black.withAlphaComponent(0.5).cgColor); c.fillEllipse(in: CGRect(x: q.x - 4.2, y: q.y - 4.2, width: 8.4, height: 8.4))
            c.setFillColor(giallo.withAlphaComponent(sin(s * .pi)).cgColor); c.fillEllipse(in: CGRect(x: q.x - 3.2, y: q.y - 3.2, width: 6.4, height: 6.4))
        }
    }
}
