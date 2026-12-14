// Uscita HDMI / secondo schermo: solo il video pulito a tutto schermo, senza pannello né scritte.
// La finestra di IM-LINK Mac con gli strumenti resta sullo schermo del Mac.
import AppKit

final class SchermoEsterno {
    let schermo = Schermo()
    private var finestra: NSWindow?
    private(set) var nome = ""

    static var nomiDisponibili: [String] { NSScreen.screens.map(\.localizedName) }

    /// Apre (o sposta) l'uscita sullo schermo con questo nome; "" o schermo assente = chiude.
    func usa(_ nomeSchermo: String) {
        guard !nomeSchermo.isEmpty, let sc = NSScreen.screens.first(where: { $0.localizedName == nomeSchermo }) else { return chiudi() }
        nome = nomeSchermo
        if finestra == nil {
            let w = NSWindow(contentRect: sc.frame, styleMask: [.borderless], backing: .buffered, defer: false, screen: sc)
            w.backgroundColor = .black
            w.isReleasedWhenClosed = false
            w.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary]
            w.level = sc == NSScreen.main ? .normal : .mainMenu + 1      // sopra barra dei menu e Dock dell'altro schermo
            let v = NSView(frame: NSRect(origin: .zero, size: sc.frame.size))
            v.wantsLayer = true
            v.layer?.backgroundColor = NSColor.black.cgColor
            schermo.strato.frame = v.bounds
            schermo.strato.autoresizingMask = [.layerWidthSizable, .layerHeightSizable]
            v.layer?.addSublayer(schermo.strato)
            w.contentView = v
            finestra = w
        }
        finestra!.setFrame(sc.frame, display: true)
        finestra!.orderFront(nil)
        NSCursor.setHiddenUntilMouseMoves(true)
    }

    func chiudi() {
        finestra?.orderOut(nil)
        finestra = nil
        nome = ""
        schermo.strato.flush()
    }

    var aperto: Bool { finestra != nil }
    var numeroFinestra: Int? { finestra?.windowNumber }
}
