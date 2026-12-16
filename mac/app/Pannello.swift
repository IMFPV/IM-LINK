// Pannello laterale nella finestra principale: comandi (REC, replay, grezzo/uscita, schermo intero),
// impostazioni dell'uscita e dati di trasmissione. Ogni modifica vale subito. Tasto D: mostra/nasconde.
import AppKit
import AVFoundation
import UniformTypeIdentifiers

/// Dati di trasmissione mostrati nella striscia sotto il video (aggiornati una volta al secondo).
struct DatiLink {
    var colore = NSColor.systemRed, stato = ""
    var mbit = 0.0, fps = 0.0
    var ricevuti = 0, persi = 0, salti = 0
    var ritardoMs = 0.0
    var obs = false
    var diretta = "off"
    var replaySec = 0.0
    var stabMs = 0.0
    var video = false
}

final class Pannello: NSObject {
    static let larghezza: CGFloat = 310
    static let altezzaStato: CGFloat = 52
    let vista = NSView()
    let striscia = NSView()          // dati di trasmissione, sotto il video
    private let scorri = NSScrollView()
    private var imp: Impostazioni
    private let cambiate: (Impostazioni) -> Void
    var azioneRallenty: () -> Void = {}
    var azioneRec: () -> Void = {}, azioneReplay: () -> Void = {}, azioneSchermo: () -> Void = {}
    var azioneDiretta: () -> Void = {}, azioneChiave: () -> Void = {}
    private let vai = NSButton(title: "Go live", target: nil, action: nil), statoDiretta = NSTextField(labelWithString: "Off")
    private let servizio = NSPopUpButton(), qualita = NSPopUpButton(), chiave = NSButton(title: "Stream key…", target: nil, action: nil)
    private let mic = NSPopUpButton(), micVol = NSSlider(), valMic = NSTextField(labelWithString: "")
    private let musica = NSPopUpButton(), musicaVol = NSSlider(), valMusica = NSTextField(labelWithString: "")
    private let livelloAudio = NSLevelIndicator()
    private var microfoni: [(String, String)] = [], inDiretta = false
    private static let kbit = [3000, 4500, 6000, 9000]

    // comandi
    private let rec = NSButton(title: "● Record", target: nil, action: nil)
    private let salvaReplay = NSButton(title: "Save replay", target: nil, action: nil)
    private let rallenty = NSButton(title: "Slow-mo", target: nil, action: nil)
    private let finestraMostra = NSSegmentedControl(labels: ["Raw video", "Output"], trackingMode: .selectOne, target: nil, action: nil)
    private let schermoIntero = NSButton(title: "Full screen", target: nil, action: nil)
    // impostazioni
    private let stab = NSPopUpButton(), intensita = NSSlider()
    private let fisheye = NSButton(checkboxWithTitle: "Correct the lens (fisheye)", target: nil, action: nil)
    private let campo = NSSlider(), zoom = NSSlider(), formato = NSPopUpButton(), inquadratura = NSSlider()
    private let logo = NSButton(checkboxWithTitle: "Show logo", target: nil, action: nil), angolo = NSPopUpButton()
    private let logoImg = NSPopUpButton(), logoDim = NSSlider(), valLogo = NSTextField(labelWithString: "")
    private let registra = NSPopUpButton()
    private let luminosita = NSSlider(), contrasto = NSSlider(), saturazione = NSSlider()
    private let valLum = NSTextField(labelWithString: ""), valCon = NSTextField(labelWithString: ""), valSat = NSTextField(labelWithString: "")
    private let azzeraColori = NSButton(title: "Reset color", target: nil, action: nil)
    private let lut = NSPopUpButton(), lutForza = NSSlider(), valLut = NSTextField(labelWithString: "")
    private let hdmi = NSPopUpButton(), hdmiSorgente = NSPopUpButton()
    private let sorgente = NSPopUpButton(), indirizzo = NSTextField(string: "")
    private var nomiSchermi: [String] = []
    private let replay = NSButton(checkboxWithTitle: "Keep the last 30 s (S saves, M slow-mo)", target: nil, action: nil)
    private let valIntensita = NSTextField(labelWithString: ""), valCampo = NSTextField(labelWithString: ""), valZoom = NSTextField(labelWithString: "")
    private let valInquadratura = NSTextField(labelWithString: "")
    // dati
    private let pallino = NSView(), statoLink = NSTextField(labelWithString: "")
    private var valori: [String: NSTextField] = [:]
    private let voci = ["Bitrate", "Frame rate", "Lost", "Live", "Delay (Mac)", "OBS", "Replay", "Stabilizer"]

    init(_ i: Impostazioni, cambiate: @escaping (Impostazioni) -> Void) {
        imp = i; self.cambiate = cambiate
        super.init()

        // --- comandi
        rec.bezelStyle = .rounded; rec.controlSize = .large; rec.font = .systemFont(ofSize: 14, weight: .bold)
        rec.bezelColor = .systemRed; rec.contentTintColor = .white
        salvaReplay.bezelStyle = .rounded; salvaReplay.controlSize = .large
        rallenty.bezelStyle = .rounded; rallenty.controlSize = .large
        schermoIntero.bezelStyle = .rounded
        finestraMostra.segmentDistribution = .fillEqually
        for (b, sel) in [(rec, #selector(premiRec)), (salvaReplay, #selector(premiReplay)), (rallenty, #selector(premiRallenty)), (schermoIntero, #selector(premiSchermo))] {
            b.target = self; b.action = sel
        }
        finestraMostra.target = self; finestraMostra.action = #selector(cambia(_:))
        rec.toolTip = "Start/stop recording (R)"; salvaReplay.toolTip = "Save the last 30 seconds (S)"
        rallenty.toolTip = "Slow-motion replay of the last 10 seconds (M). Press again to go back to live."
        finestraMostra.toolTip = "What the window shows (U). Fly with Raw video: it has the lowest delay."
        schermoIntero.toolTip = "Full screen (F)"

        // --- impostazioni
        stab.addItems(withTitles: ["Off", "Instant (no delay)", "Smooth (+0.1–0.2 s)"])
        formato.addItems(withTitles: Formato.allCases.map(\.nome))
        angolo.addItems(withTitles: ["Top left", "Top right", "Bottom left", "Bottom right"])
        registra.addItems(withTitles: ["Output (as set here)", "Original from goggles", "Both (two files)", "Whole window (with panel)"])
        hdmiSorgente.addItems(withTitles: ["Output (clean, as set here)", "Raw video (lowest delay)"])
        sorgente.addItems(withTitles: ["DJI liveview (~10 Mbit/s)", "IM-TAP stream (up to 60 Mbit/s)"])
        indirizzo.placeholderString = "127.0.0.1:5901"; indirizzo.font = .monospacedSystemFont(ofSize: 11, weight: .regular)
        indirizzo.toolTip = "IM-TAP stream address: leave the default."
        intensita.minValue = 0; intensita.maxValue = 1
        campo.minValue = 120; campo.maxValue = 175
        zoom.minValue = 1; zoom.maxValue = 2
        logoDim.minValue = 0.5; logoDim.maxValue = 2
        logoImg.lineBreakMode = .byTruncatingMiddle
        logoImg.widthAnchor.constraint(equalToConstant: 180).isActive = true
        vai.bezelStyle = .rounded; vai.controlSize = .large; vai.font = .systemFont(ofSize: 13, weight: .bold)
        vai.target = self; vai.action = #selector(premiDiretta)
        chiave.bezelStyle = .rounded; chiave.controlSize = .small; chiave.target = self; chiave.action = #selector(premiChiave)
        statoDiretta.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium); statoDiretta.textColor = .secondaryLabelColor
        statoDiretta.lineBreakMode = .byTruncatingTail
        statoDiretta.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        servizio.addItems(withTitles: Servizio.tutti.map(\.nome))
        qualita.addItems(withTitles: Pannello.kbit.map { String(format: "%g Mbit/s", Double($0) / 1000) })
        micVol.minValue = 0; micVol.maxValue = 2
        musicaVol.minValue = 0; musicaVol.maxValue = 1
        livelloAudio.levelIndicatorStyle = .continuousCapacity
        livelloAudio.minValue = 0; livelloAudio.maxValue = 1; livelloAudio.warningValue = 0.8; livelloAudio.criticalValue = 0.97
        for p in [mic, musica] { p.lineBreakMode = .byTruncatingMiddle; p.widthAnchor.constraint(equalToConstant: 180).isActive = true }
        microfoni = Audio.microfoni()
        for n in [NSNotification.Name.AVCaptureDeviceWasConnected, NSNotification.Name.AVCaptureDeviceWasDisconnected] {
            NotificationCenter.default.addObserver(forName: n, object: nil, queue: .main) { [weak self] _ in
                self?.microfoni = Audio.microfoni(); self?.mostraValori()
            }
        }
        luminosita.minValue = -1; luminosita.maxValue = 1
        contrasto.minValue = 0; contrasto.maxValue = 2
        saturazione.minValue = 0; saturazione.maxValue = 2
        azzeraColori.bezelStyle = .rounded; azzeraColori.controlSize = .small
        azzeraColori.target = self; azzeraColori.action = #selector(premiAzzera)
        lutForza.minValue = 0; lutForza.maxValue = 1
        lut.lineBreakMode = .byTruncatingMiddle
        lut.widthAnchor.constraint(equalToConstant: 180).isActive = true
        inquadratura.minValue = -1; inquadratura.maxValue = 1
        for c in [servizio, qualita, mic, micVol, musica, musicaVol, stab, formato, angolo, logoImg, registra, lut, hdmi, hdmiSorgente, sorgente, indirizzo] as [NSControl] + [intensita, campo, zoom, inquadratura, luminosita, contrasto, saturazione, lutForza, logoDim, fisheye, logo, replay] {
            c.target = self; c.action = #selector(cambia(_:)); c.controlSize = .small
        }
        for s in [micVol, musicaVol, intensita, campo, zoom, inquadratura, luminosita, contrasto, saturazione, lutForza, logoDim] { s.isContinuous = true }
        for v in [valIntensita, valCampo, valZoom, valInquadratura, valLum, valCon, valSat, valLut, valLogo, valMic, valMusica] {
            v.font = .monospacedDigitSystemFont(ofSize: 11, weight: .regular); v.textColor = .secondaryLabelColor
            v.alignment = .right; v.widthAnchor.constraint(equalToConstant: 42).isActive = true
        }

        let interno = Pannello.larghezza - 32
        func riga(_ t: String, _ v: NSView, _ extra: NSView? = nil) -> NSView {
            let l = NSTextField(labelWithString: t); l.font = .systemFont(ofSize: 12); l.textColor = .secondaryLabelColor
            l.widthAnchor.constraint(equalToConstant: 82).isActive = true
            let r = NSStackView(views: [l, v] + (extra.map { [$0] } ?? [])); r.spacing = 6
            r.widthAnchor.constraint(equalToConstant: interno).isActive = true
            return r
        }
        func sezione(_ t: String) -> NSView {
            let l = NSTextField(labelWithString: t.uppercased())
            l.font = .systemFont(ofSize: 11, weight: .bold); l.textColor = giallo
            return l
        }
        func nota(_ t: String) -> NSView {
            let l = NSTextField(wrappingLabelWithString: t); l.font = .systemFont(ofSize: 10.5); l.textColor = .tertiaryLabelColor
            l.preferredMaxLayoutWidth = interno; l.widthAnchor.constraint(equalToConstant: interno).isActive = true
            return l
        }
        func linea() -> NSView {
            let b = NSBox(); b.boxType = .separator
            b.widthAnchor.constraint(equalToConstant: interno).isActive = true
            return b
        }
        var tuttiPulsanti = [rec, salvaReplay, rallenty]
        let pulsanti = NSStackView(views: tuttiPulsanti); pulsanti.distribution = .fillEqually; pulsanti.spacing = 8
        pulsanti.widthAnchor.constraint(equalToConstant: interno).isActive = true
        let vistaRiga = NSStackView(views: [finestraMostra, schermoIntero]); vistaRiga.spacing = 8
        vistaRiga.widthAnchor.constraint(equalToConstant: interno).isActive = true

        // --- dati
        pallino.wantsLayer = true; pallino.layer?.cornerRadius = 5
        pallino.widthAnchor.constraint(equalToConstant: 10).isActive = true
        pallino.heightAnchor.constraint(equalToConstant: 10).isActive = true
        statoLink.font = .systemFont(ofSize: 13, weight: .semibold); statoLink.textColor = .white
        let statoRiga = NSStackView(views: [pallino, statoLink]); statoRiga.spacing = 8
        statoRiga.toolTip = "Connection to the goggles"
        // larghezza fissa: i dati a fianco non saltano quando cambia il testo
        statoRiga.widthAnchor.constraint(equalToConstant: 255).isActive = true
        let riga0 = NSStackView(); riga0.orientation = .horizontal; riga0.spacing = 11; riga0.alignment = .centerY
        riga0.edgeInsets = NSEdgeInsets(top: 0, left: 16, bottom: 0, right: 16)
        riga0.addView(statoRiga, in: .leading)
        for (n, v) in voci.enumerated() {
            let l = NSTextField(labelWithString: v); l.font = .systemFont(ofSize: 10); l.textColor = .secondaryLabelColor
            let x = NSTextField(labelWithString: "—"); x.font = .monospacedDigitSystemFont(ofSize: 12, weight: .medium)
            x.textColor = .white
            valori[v] = x
            let c = NSStackView(views: [l, x]); c.orientation = .vertical; c.alignment = .leading; c.spacing = 1
            c.widthAnchor.constraint(greaterThanOrEqualToConstant: 60).isActive = true
            riga0.addView(c, in: .leading)
            // finestra stretta: spariscono prima le voci meno importanti, quelle in fondo
            riga0.setVisibilityPriority(NSStackView.VisibilityPriority(Float(900 - n * 10)), for: c)
        }
        riga0.setClippingResistancePriority(.defaultLow, for: .horizontal)
        let bordo = NSBox(); bordo.boxType = .separator
        striscia.wantsLayer = true; striscia.layer?.backgroundColor = NSColor(white: 0.13, alpha: 1).cgColor
        for v in [riga0, bordo] { v.translatesAutoresizingMaskIntoConstraints = false; striscia.addSubview(v) }
        NSLayoutConstraint.activate([
            riga0.leadingAnchor.constraint(equalTo: striscia.leadingAnchor), riga0.trailingAnchor.constraint(equalTo: striscia.trailingAnchor),
            riga0.centerYAnchor.constraint(equalTo: striscia.centerYAnchor),
            bordo.topAnchor.constraint(equalTo: striscia.topAnchor),
            bordo.leadingAnchor.constraint(equalTo: striscia.leadingAnchor), bordo.trailingAnchor.constraint(equalTo: striscia.trailingAnchor),
        ])

        let col = NSStackView(views: [
            sezione("Controls"), pulsanti, vistaRiga,
            nota("Fly with Raw video: it has the lowest delay. Output is what OBS, recording and replay get."),
            linea(),
            sezione("Video source"), riga("Video from", sorgente), riga("Address", indirizzo),
            nota("IM-TAP: native video, for goggles with the IM-TAP mod. Without it, choose DJI liveview."),
            linea(),
            sezione("Recording and replay"), riga("R records", registra), replay,
            linea(),
            sezione("Live streaming"), NSStackView(views: [vai, statoDiretta]),
            riga("Service", servizio, chiave), riga("Quality", qualita),
            riga("Microphone", mic), riga("Mic volume", micVol, valMic),
            riga("Music", musica), riga("Music volume", musicaVol, valMusica), riga("Audio level", livelloAudio),
            linea(),
            sezione("Stabilization"), riga("Mode", stab), riga("Strength", intensita, valIntensita),
            nota("More strength = more crop = bigger shakes corrected. Smooth is steadier but reaches OBS up to 0.2 s later."),
            linea(),
            sezione("Lens and framing"), fisheye, riga("Lens FOV", campo, valCampo), riga("Zoom", zoom, valZoom),
            riga("Format", formato), riga("Framing", inquadratura, valInquadratura),
            linea(),
            sezione("Color"), riga("Brightness", luminosita, valLum), riga("Contrast", contrasto, valCon),
            riga("Saturation", saturazione, valSat), azzeraColori, riga("LUT", lut), riga("Amount", lutForza, valLut),
            linea(),
            sezione("Logo"), NSStackView(views: [logo, angolo]), riga("Image", logoImg), riga("Size", logoDim, valLogo),
            linea(),
            sezione("HDMI / second screen"), riga("Screen", hdmi), riga("Shows", hdmiSorgente),
            nota("Only the clean video goes there, full screen: no panel, no stats. Connect a TV or monitor to the Mac first."),
        ])
        col.orientation = .vertical; col.alignment = .leading; col.spacing = 7
        col.setCustomSpacing(10, after: pulsanti)
        col.edgeInsets = NSEdgeInsets(top: 38, left: 16, bottom: 16, right: 16)   // 38: sotto la barra del titolo
        col.translatesAutoresizingMaskIntoConstraints = false

        let documento = NSView(); documento.translatesAutoresizingMaskIntoConstraints = false
        documento.addSubview(col)
        NSLayoutConstraint.activate([
            col.topAnchor.constraint(equalTo: documento.topAnchor), col.leadingAnchor.constraint(equalTo: documento.leadingAnchor),
            col.trailingAnchor.constraint(equalTo: documento.trailingAnchor), col.bottomAnchor.constraint(equalTo: documento.bottomAnchor),
        ])
        let clip = Capovolta()
        scorri.contentView = clip
        scorri.documentView = documento
        scorri.hasVerticalScroller = true; scorri.autohidesScrollers = true
        scorri.drawsBackground = false
        scorri.scrollerStyle = .overlay
        vista.wantsLayer = true; vista.layer?.backgroundColor = NSColor(white: 0.09, alpha: 1).cgColor
        for v in [scorri] { v.translatesAutoresizingMaskIntoConstraints = false; vista.addSubview(v) }
        NSLayoutConstraint.activate([
            scorri.topAnchor.constraint(equalTo: vista.topAnchor),
            scorri.leadingAnchor.constraint(equalTo: vista.leadingAnchor), scorri.trailingAnchor.constraint(equalTo: vista.trailingAnchor),
            scorri.bottomAnchor.constraint(equalTo: vista.bottomAnchor),
        ])
        NSLayoutConstraint.activate([
            documento.leadingAnchor.constraint(equalTo: clip.leadingAnchor),
            documento.trailingAnchor.constraint(equalTo: clip.trailingAnchor),
            documento.topAnchor.constraint(equalTo: clip.topAnchor),
        ])
        mostraValori()
    }

    /// All'avvio il pannello parte dall'alto.
    func inCima() {
        vista.layoutSubtreeIfNeeded()
        scorri.contentView.scroll(to: .zero)
        scorri.reflectScrolledClipView(scorri.contentView)
    }

    /// Clip view con l'origine in alto, così il pannello parte dall'alto e scorre verso il basso.
    private final class Capovolta: NSClipView { override var isFlipped: Bool { true } }

    private func mostraValori() {
        stab.selectItem(at: imp.stabilizzazione.rawValue)
        intensita.doubleValue = imp.intensita; valIntensita.stringValue = String(format: "%.0f%%", imp.intensita * 100)
        fisheye.state = imp.fisheye ? .on : .off
        campo.doubleValue = imp.campoLente; valCampo.stringValue = String(format: "%.0f°", imp.campoLente)
        zoom.doubleValue = imp.zoom; valZoom.stringValue = String(format: "%.2f×", imp.zoom)
        formato.selectItem(at: imp.formato.rawValue)
        inquadratura.doubleValue = imp.inquadratura; valInquadratura.stringValue = String(format: "%+.0f%%", imp.inquadratura * 100)
        logo.state = imp.logo ? .on : .off
        angolo.selectItem(at: imp.angoloLogo)
        registra.selectItem(at: imp.registra.rawValue)
        luminosita.doubleValue = imp.luminosita; valLum.stringValue = String(format: "%+.0f%%", imp.luminosita * 100)
        contrasto.doubleValue = imp.contrasto; valCon.stringValue = String(format: "%.0f%%", imp.contrasto * 100)
        saturazione.doubleValue = imp.saturazione; valSat.stringValue = String(format: "%.0f%%", imp.saturazione * 100)
        azzeraColori.isEnabled = imp.luminosita != 0 || imp.contrasto != 1 || imp.saturazione != 1
        lut.removeAllItems()
        lut.addItem(withTitle: "Off")
        if !imp.lut.isEmpty {
            lut.menu?.addItem(withTitle: (imp.lut as NSString).lastPathComponent, action: nil, keyEquivalent: "")
            lut.selectItem(at: 1)
        }
        lut.menu?.addItem(withTitle: "Choose .cube file…", action: nil, keyEquivalent: "")
        lutForza.doubleValue = imp.lutForza; valLut.stringValue = String(format: "%.0f%%", imp.lutForza * 100)
        lutForza.isEnabled = !imp.lut.isEmpty
        replay.state = imp.replay ? .on : .off
        finestraMostra.selectedSegment = imp.mostraUscita ? 1 : 0
        intensita.isEnabled = imp.stabilizzazione != .spenta
        campo.isEnabled = imp.fisheye
        servizio.selectItem(at: imp.servizio)
        qualita.selectItem(at: Pannello.kbit.firstIndex(of: imp.kbit) ?? 2)
        mic.removeAllItems(); mic.addItem(withTitle: "Off")
        for (_, n) in microfoni { mic.menu?.addItem(withTitle: n, action: nil, keyEquivalent: "") }
        if let k = microfoni.firstIndex(where: { $0.0 == imp.audio.mic }) { mic.selectItem(at: k + 1) }
        else if !imp.audio.mic.isEmpty { mic.menu?.addItem(withTitle: "Not connected", action: nil, keyEquivalent: ""); mic.selectItem(at: microfoni.count + 1) }
        musica.removeAllItems(); musica.addItem(withTitle: "Off")
        if !imp.audio.musica.isEmpty {
            musica.menu?.addItem(withTitle: (imp.audio.musica as NSString).lastPathComponent, action: nil, keyEquivalent: "")
            musica.selectItem(at: 1)
        }
        musica.menu?.addItem(withTitle: "Choose audio file…", action: nil, keyEquivalent: "")
        micVol.doubleValue = imp.audio.micVol; valMic.stringValue = String(format: "%.0f%%", imp.audio.micVol * 100)
        musicaVol.doubleValue = imp.audio.musicaVol; valMusica.stringValue = String(format: "%.0f%%", imp.audio.musicaVol * 100)
        micVol.isEnabled = !imp.audio.mic.isEmpty; musicaVol.isEnabled = !imp.audio.musica.isEmpty
        for c in [servizio, qualita, chiave, formato] as [NSControl] { c.isEnabled = !inDiretta }
        inquadratura.isEnabled = imp.formato != .f4x3 || imp.zoom > 1
        angolo.isEnabled = imp.logo
        logoImg.removeAllItems()
        logoImg.addItem(withTitle: "IMFPV")
        if !imp.logoFile.isEmpty { logoImg.menu?.addItem(withTitle: imp.logoNome, action: nil, keyEquivalent: "") }
        logoImg.menu?.addItem(withTitle: "Choose image…", action: nil, keyEquivalent: "")
        logoImg.selectItem(at: imp.logoMio && !imp.logoFile.isEmpty ? 1 : 0)
        logoDim.doubleValue = imp.logoDim; valLogo.stringValue = String(format: "%.0f%%", imp.logoDim * 100)
        logoDim.isEnabled = imp.logo
        salvaReplay.isEnabled = imp.replay; rallenty.isEnabled = imp.replay
        hdmi.removeAllItems()
        hdmi.addItem(withTitle: "Off")
        if nomiSchermi.isEmpty { hdmi.addItem(withTitle: "No external screen"); hdmi.lastItem?.isEnabled = false }
        hdmi.addItems(withTitles: nomiSchermi)
        hdmi.autoenablesItems = false
        if !imp.hdmiSchermo.isEmpty {
            if !nomiSchermi.contains(imp.hdmiSchermo) { hdmi.addItem(withTitle: imp.hdmiSchermo + " (not connected)") }
            hdmi.selectItem(at: hdmi.numberOfItems - 1)
            if let i = nomiSchermi.firstIndex(of: imp.hdmiSchermo) { hdmi.selectItem(withTitle: nomiSchermi[i]) }
        } else { hdmi.selectItem(at: 0) }
        hdmiSorgente.selectItem(at: imp.hdmiUscita ? 0 : 1)
        sorgente.selectItem(at: imp.imtap ? 1 : 0)
        if indirizzo.currentEditor() == nil { indirizzo.stringValue = imp.imtapIndirizzo }
        indirizzo.isEnabled = imp.imtap
        hdmiSorgente.isEnabled = !imp.hdmiSchermo.isEmpty
    }

    func imposta(_ i: Impostazioni) { imp = i; mostraValori() }

    /// Schermi esterni disponibili per l'uscita HDMI (quello della finestra principale escluso).
    func schermi(_ nomi: [String]) { nomiSchermi = nomi; mostraValori() }

    /// Stato del pulsante REC: nil = fermo, altrimenti il tempo trascorso.
    func registrazione(_ secondi: Int?) {
        if let s = secondi {
            rec.title = String(format: "■ Stop  %d:%02d", s / 60, s % 60)
            rec.bezelColor = NSColor(calibratedRed: 0.55, green: 0, blue: 0, alpha: 1)
        } else {
            rec.title = "● Record"
            rec.bezelColor = .systemRed
        }
    }

    func dati(_ d: DatiLink) {
        pallino.layer?.backgroundColor = d.colore.cgColor
        statoLink.stringValue = d.stato
        let tot = d.persi + d.ricevuti
        let perc = tot > 0 ? Double(d.persi) * 100 / Double(tot) : 0
        let n = NumberFormatter(); n.numberStyle = .decimal; n.locale = Locale(identifier: "en_US")
        func f(_ x: Int) -> String { n.string(from: NSNumber(value: x)) ?? "\(x)" }
        let v: [String: String] = [
            "Bitrate": d.video ? String(format: "%.1f Mbit/s", d.mbit) : "—",
            "Frame rate": d.video ? String(format: "%.0f fps", d.fps) : "—",
            "Lost": String(format: "%.2f%%", perc),
            "Live": d.diretta,
            "Delay (Mac)": d.video ? String(format: "%.0f ms", d.ritardoMs) : "—",
            "OBS": d.obs ? "connected" : "—",
            "Replay": imp.replay ? String(format: "%.0f s", d.replaySec) : "off",
            "Stabilizer": imp.stabilizzazione == .spenta ? "off" : String(format: "%.1f ms", d.stabMs),
        ]
        for (k, t) in v { valori[k]?.stringValue = t }
        valori["Lost"]?.textColor = perc > 1 ? .systemOrange : .white
        valori["Lost"]?.toolTip = "\(f(d.persi)) lost of \(f(tot)) packets, \(f(d.salti)) resyncs"
        valori["Delay (Mac)"]?.toolTip = "From the packet reaching the Mac to the screen"
    }

    /// Solo prove: come scegliere un logo dal pannello.
    func provaLogo(_ u: URL) { usaLogo(u); mostraValori(); cambiate(imp) }
    /// Solo prove: scorre fino ai colori; con `azzera` preme davvero i comandi.
    func provaColori(azzera: Bool) {
        vista.layoutSubtreeIfNeeded()
        let r = azzeraColori.convert(azzeraColori.bounds, to: scorri.documentView)
        scorri.documentView?.scrollToVisible(r.insetBy(dx: 0, dy: -150))
        if azzera { azzeraColori.performClick(nil) } else { luminosita.doubleValue = 0.3; luminosita.sendAction(luminosita.action, to: luminosita.target) }
    }
    @objc private func premiAzzera() {
        imp.luminosita = 0; imp.contrasto = 1; imp.saturazione = 1
        mostraValori()
        cambiate(imp)
    }
    @objc private func premiRec() { azioneRec() }
    @objc private func premiReplay() { azioneReplay() }
    @objc private func premiRallenty() { azioneRallenty() }
    @objc private func premiSchermo() { azioneSchermo() }

    private func scegliMusica() {
        let o = NSOpenPanel()
        o.allowedContentTypes = [.audio]
        o.message = "Choose the music for the live stream. It repeats when it ends."
        if o.runModal() == .OK, let u = o.url { imp.audio.musica = u.path }
        mostraValori()
        cambiate(imp)
    }

    private func scegliMic(_ k: Int) {
        guard k >= 1, k <= microfoni.count else {
            if k == 0 { imp.audio.mic = "" }
            mostraValori(); return cambiate(imp)
        }
        let id = microfoni[k - 1].0
        AVCaptureDevice.requestAccess(for: .audio) { ok in
            DispatchQueue.main.async { [self] in
                if ok { imp.audio.mic = id }
                mostraValori(); cambiate(imp)
                guard !ok else { return }
                let a = NSAlert(); a.messageText = "The microphone is blocked"
                a.informativeText = "Turn on IM-LINK Mac in System Settings › Privacy & Security › Microphone."
                a.runModal()
            }
        }
    }

    /// Stato della diretta, una volta al secondo.
    func diretta(_ d: Diretta.Stato) {
        if d.attiva != inDiretta { inDiretta = d.attiva; mostraValori() }
        vai.title = d.attiva ? "■ End live" : "Go live"
        vai.bezelColor = d.attiva ? .systemRed : nil
        statoDiretta.stringValue = d.inOnda ? String(format: "● %d:%02d  %.1f Mbit/s", d.secondi / 60, d.secondi % 60, d.mbit) : d.testo
        statoDiretta.textColor = d.inOnda ? .systemRed : .secondaryLabelColor
    }
    func livello(_ p: Float) { livelloAudio.doubleValue = Double(p) }

    @objc private func premiDiretta() { azioneDiretta() }
    @objc private func premiChiave() { azioneChiave() }

    private func scegliLogo() {
        let o = NSOpenPanel()
        o.allowedContentTypes = [.image]
        o.message = "Choose your logo. A PNG with a transparent background works best."
        if o.runModal() == .OK, let u = o.url { usaLogo(u) }
        mostraValori()
        cambiate(imp)
    }

    /// Ne tiene una copia: il logo resta anche se poi sposti o cancelli il file originale.
    func usaLogo(_ u: URL) {
        do {
            guard let img = NSImage(contentsOf: u), let g = Uscita.disegnaLogo(img, tondo: false)?.makeImage(),
                  let png = NSBitmapImageRep(cgImage: g).representation(using: .png, properties: [:])
            else { throw CocoaError(.fileReadCorruptFile) }
            let dir = try FileManager.default.url(for: .applicationSupportDirectory, in: .userDomainMask, appropriateFor: nil, create: true)
                .appendingPathComponent("IM-LINK Mac")
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            let f = dir.appendingPathComponent("logo-\(Int(Date().timeIntervalSince1970 * 1000)).png")
            try png.write(to: f)
            let vecchio = imp.logoFile
            imp.logoFile = f.path; imp.logoNome = u.lastPathComponent; imp.logoMio = true; imp.logo = true
            if (vecchio as NSString).deletingLastPathComponent == dir.path { try? FileManager.default.removeItem(atPath: vecchio) }
        } catch {
            let a = NSAlert(); a.messageText = "Cannot use this image"; a.informativeText = "Try a PNG or JPG file."; a.runModal()
        }
    }

    private func scegliLut() {
        let o = NSOpenPanel()
        o.allowedContentTypes = [UTType(filenameExtension: "cube") ?? .data]
        o.message = "Choose a 3D LUT (.cube) for the output video"
        if o.runModal() == .OK, let u = o.url { imp.lut = u.path; imp.lutForza = 1 }
        mostraValori()
        cambiate(imp)
    }

    @objc private func cambia(_ s: Any?) {
        if (s as? NSPopUpButton) === lut {
            if lut.indexOfSelectedItem == lut.numberOfItems - 1 { return scegliLut() }
            if lut.indexOfSelectedItem == 0 { imp.lut = "" }
        }
        if (s as? NSPopUpButton) === logoImg {
            if logoImg.indexOfSelectedItem == logoImg.numberOfItems - 1 { return scegliLogo() }
            imp.logoMio = logoImg.indexOfSelectedItem == 1
        }
        if (s as? NSPopUpButton) === mic { return scegliMic(mic.indexOfSelectedItem) }
        if (s as? NSPopUpButton) === musica {
            if musica.indexOfSelectedItem == musica.numberOfItems - 1 { return scegliMusica() }
            if musica.indexOfSelectedItem == 0 { imp.audio.musica = "" }
        }
        imp.servizio = max(0, servizio.indexOfSelectedItem)
        imp.kbit = Pannello.kbit[max(0, qualita.indexOfSelectedItem)]
        imp.audio.micVol = (micVol.doubleValue * 100).rounded() / 100
        imp.audio.musicaVol = (musicaVol.doubleValue * 100).rounded() / 100
        imp.logoDim = (logoDim.doubleValue * 100).rounded() / 100
        imp.lutForza = lutForza.doubleValue
        // passi dell'1%: così si torna esattamente a "com'è"
        imp.luminosita = (luminosita.doubleValue * 100).rounded() / 100
        imp.contrasto = (contrasto.doubleValue * 100).rounded() / 100
        imp.saturazione = (saturazione.doubleValue * 100).rounded() / 100
        imp.stabilizzazione = Stabilizzazione(rawValue: stab.indexOfSelectedItem) ?? .spenta
        imp.intensita = intensita.doubleValue
        imp.fisheye = fisheye.state == .on
        imp.campoLente = campo.doubleValue.rounded()
        imp.zoom = (zoom.doubleValue * 100).rounded() / 100
        imp.formato = Formato(rawValue: formato.indexOfSelectedItem) ?? .f4x3
        imp.inquadratura = inquadratura.doubleValue
        imp.logo = logo.state == .on
        imp.angoloLogo = angolo.indexOfSelectedItem
        imp.registra = CosaRegistrare(rawValue: registra.indexOfSelectedItem) ?? .uscita
        imp.replay = replay.state == .on
        imp.mostraUscita = finestraMostra.selectedSegment == 1
        if let t = hdmi.titleOfSelectedItem, nomiSchermi.contains(t) { imp.hdmiSchermo = t }
        else if hdmi.indexOfSelectedItem == 0 { imp.hdmiSchermo = "" }
        imp.hdmiUscita = hdmiSorgente.indexOfSelectedItem == 0
        imp.imtap = sorgente.indexOfSelectedItem == 1
        let a = indirizzo.stringValue.trimmingCharacters(in: .whitespaces)
        imp.imtapIndirizzo = a.isEmpty ? "127.0.0.1:5901" : a
        mostraValori()
        cambiate(imp)
    }
}
