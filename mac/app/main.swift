// IM-LINK Mac — finestra, stato del collegamento, schermo intero.
// Uso normale: doppio clic. Prove: IM-LINK --goggles 127.0.0.1:9003 [--prova SECONDI CARTELLA]
import AppKit
import AVFoundation
import CoreImage
import UniformTypeIdentifiers

/// "0.3 (build 20261210.1950)" dal pacchetto; "prova" se lanciata fuori dall'app.
let versione: String = {
    let i = Bundle.main.infoDictionary
    guard let v = i?["CFBundleShortVersionString"] as? String else { return "prova" }
    return "\(v) (build \(i?["CFBundleVersion"] as? String ?? "?"))"
}()

let giallo = NSColor(srgbRed: 0xfe / 255, green: 0xd4 / 255, blue: 0x01 / 255, alpha: 1)

/// Riceve le immagini decodificate e le mostra subito, senza orologio di riproduzione.
final class Schermo {
    let strato = AVSampleBufferDisplayLayer()
    private let lucchetto = NSLock()
    private var contate = 0
    private var ultima: CVPixelBuffer?
    private var ritardi: [Double] = []
    var arrivo = 0.0                      // scritto e letto solo dal thread di decodifica
    private var formato: CMVideoFormatDescription?
    private let lucchettoStrato = NSLock()

    init() {
        strato.videoGravity = .resizeAspect
        strato.backgroundColor = NSColor.black.cgColor
    }

    /// Conta un fotogramma ricevuto (per fps e ritardo), anche se a schermo va l'uscita.
    func conta(_ pb: CVPixelBuffer) {
        lucchetto.lock()
        contate += 1
        ultima = pb
        let r = adesso() - arrivo
        if ritardi.count < 100_000 { ritardi.append(r) }
        ritardoMedio = ritardoMedio == 0 ? r : ritardoMedio * 0.97 + r * 0.03
        lucchetto.unlock()
    }
    private var ritardoMedio = 0.0
    var ritardoRecente: Double { lucchetto.lock(); defer { lucchetto.unlock() }; return ritardoMedio }

    /// Mette l'immagine a schermo subito (chiamata dal thread di decodifica o da quello dell'uscita).
    func mostra(_ pb: CVPixelBuffer) {
        lucchettoStrato.lock(); defer { lucchettoStrato.unlock() }
        if formato == nil || !CMVideoFormatDescriptionMatchesImageBuffer(formato!, imageBuffer: pb) {
            formato = nil
            CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: pb, formatDescriptionOut: &formato)
        }
        guard let f = formato else { return }
        var tempi = CMSampleTimingInfo(duration: .invalid, presentationTimeStamp: CMClockGetTime(CMClockGetHostTimeClock()),
                                       decodeTimeStamp: .invalid)
        var sb: CMSampleBuffer?
        CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: pb, formatDescription: f,
                                                 sampleTiming: &tempi, sampleBufferOut: &sb)
        guard let b = sb else { return }
        if let a = CMSampleBufferGetSampleAttachmentsArray(b, createIfNecessary: true) as? [NSMutableDictionary] {
            a.first?[kCMSampleAttachmentKey_DisplayImmediately as NSString] = true
        }
        if strato.status == .failed || !strato.isReadyForMoreMediaData { strato.flush() }
        strato.enqueue(b)
    }

    var immagini: Int { lucchetto.lock(); defer { lucchetto.unlock() }; return contate }
    func perProva() -> (CVPixelBuffer?, [Double]) { lucchetto.lock(); defer { lucchetto.unlock() }; return (ultima, ritardi) }
}

final class Vista: NSView {
    let schermo: Schermo
    let attesa = NSStackView(), scena = Animazione()
    let titolo = NSTextField(labelWithString: "")
    let aiuto = NSTextField(wrappingLabelWithString: "")
    var aiutoStile = NSParagraphStyle()
    private var barraInBasso: [NSLayoutConstraint] = [], barraAlCentro: [NSLayoutConstraint] = []
    let barra = NSView()
    let pallino = NSView()
    let dati = NSTextField(labelWithString: "")
    let rec = NSTextField(labelWithString: "")
    let messaggio = NSTextField(labelWithString: "")

    init(_ s: Schermo) {
        schermo = s
        super.init(frame: NSRect(x: 0, y: 0, width: 960, height: 720))
        wantsLayer = true
        layer?.backgroundColor = NSColor.black.cgColor
        layer?.addSublayer(s.strato)

        let logo = NSImageView()
        logo.image = Bundle.main.image(forResource: "logo")
        logo.wantsLayer = true
        logo.layer?.cornerRadius = 45
        logo.layer?.masksToBounds = true
        logo.widthAnchor.constraint(equalToConstant: 90).isActive = true
        logo.heightAnchor.constraint(equalToConstant: 90).isActive = true
        logo.imageScaling = .scaleProportionallyUpOrDown
        let nome = NSTextField(labelWithString: "")
        let titoloApp = NSMutableAttributedString(string: "IM-LINK", attributes: [.foregroundColor: giallo])
        titoloApp.append(NSAttributedString(string: " Mac", attributes: [.foregroundColor: NSColor.white]))
        nome.font = .systemFont(ofSize: 34, weight: .heavy); nome.textColor = giallo
        titoloApp.addAttribute(.font, value: NSFont.systemFont(ofSize: 34, weight: .heavy), range: NSRange(location: 0, length: titoloApp.length))
        nome.attributedStringValue = titoloApp
        let ver = NSTextField(labelWithString: "version " + versione)
        ver.font = .monospacedDigitSystemFont(ofSize: 11, weight: .regular); ver.textColor = NSColor(white: 0.5, alpha: 1)
        titolo.font = .systemFont(ofSize: 19, weight: .semibold); titolo.textColor = .white
        titolo.alignment = .center
        aiuto.font = .systemFont(ofSize: 14); aiuto.textColor = NSColor(white: 0.62, alpha: 1)
        aiuto.alignment = .center; aiuto.isSelectable = false
        aiuto.preferredMaxLayoutWidth = 440
        aiuto.widthAnchor.constraint(equalToConstant: 440).isActive = true
        let stile = NSMutableParagraphStyle(); stile.alignment = .center; stile.lineSpacing = 3
        aiutoStile = stile
        attesa.orientation = .vertical; attesa.alignment = .centerX; attesa.spacing = 10
        [logo, nome, ver, scena, titolo, aiuto].forEach(attesa.addArrangedSubview)
        attesa.setCustomSpacing(10, after: logo)
        attesa.setCustomSpacing(2, after: nome)
        attesa.setCustomSpacing(20, after: ver)
        attesa.setCustomSpacing(20, after: scena)
        attesa.translatesAutoresizingMaskIntoConstraints = false
        addSubview(attesa)

        barra.wantsLayer = true
        barra.layer?.backgroundColor = NSColor(white: 0.12, alpha: 0.85).cgColor
        barra.layer?.cornerRadius = 15
        pallino.wantsLayer = true; pallino.layer?.cornerRadius = 5
        dati.font = .monospacedDigitSystemFont(ofSize: 13, weight: .medium); dati.textColor = .white
        dati.lineBreakMode = .byTruncatingTail
        dati.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        for v in [barra, pallino, dati] { v.translatesAutoresizingMaskIntoConstraints = false }
        barra.addSubview(pallino); barra.addSubview(dati); addSubview(barra)
        rec.font = .monospacedDigitSystemFont(ofSize: 15, weight: .bold); rec.textColor = .white
        rec.wantsLayer = true; rec.drawsBackground = true; rec.backgroundColor = .systemRed
        rec.layer?.cornerRadius = 6; rec.layer?.masksToBounds = true
        rec.translatesAutoresizingMaskIntoConstraints = false; rec.isHidden = true
        addSubview(rec)
        messaggio.font = .systemFont(ofSize: 15, weight: .semibold); messaggio.textColor = .black
        messaggio.wantsLayer = true; messaggio.drawsBackground = true; messaggio.backgroundColor = giallo
        messaggio.translatesAutoresizingMaskIntoConstraints = false; messaggio.isHidden = true
        addSubview(messaggio)
        let larga = scena.widthAnchor.constraint(equalTo: widthAnchor, multiplier: 0.46)
        larga.priority = .defaultLow
        NSLayoutConstraint.activate([
            attesa.centerXAnchor.constraint(equalTo: centerXAnchor),
            scena.heightAnchor.constraint(equalTo: scena.widthAnchor, multiplier: Animazione.alto / Animazione.largo),
            scena.widthAnchor.constraint(lessThanOrEqualTo: widthAnchor, multiplier: 0.9),
            scena.heightAnchor.constraint(lessThanOrEqualTo: heightAnchor, multiplier: 0.34),
            larga,
            attesa.centerYAnchor.constraint(equalTo: centerYAnchor),
            barra.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -16),
            barra.heightAnchor.constraint(equalToConstant: 30),
            barra.leadingAnchor.constraint(greaterThanOrEqualTo: leadingAnchor, constant: 14),
            barra.trailingAnchor.constraint(lessThanOrEqualTo: trailingAnchor, constant: -14),
            attesa.bottomAnchor.constraint(lessThanOrEqualTo: barra.topAnchor, constant: -20),
            pallino.leadingAnchor.constraint(equalTo: barra.leadingAnchor, constant: 12),
            pallino.centerYAnchor.constraint(equalTo: barra.centerYAnchor),
            pallino.widthAnchor.constraint(equalToConstant: 10),
            pallino.heightAnchor.constraint(equalToConstant: 10),
            dati.leadingAnchor.constraint(equalTo: pallino.trailingAnchor, constant: 8),
            dati.trailingAnchor.constraint(equalTo: barra.trailingAnchor, constant: -12),
            dati.centerYAnchor.constraint(equalTo: barra.centerYAnchor),
            rec.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -14),
            rec.topAnchor.constraint(equalTo: topAnchor, constant: 36),
            messaggio.centerXAnchor.constraint(equalTo: centerXAnchor),
            messaggio.topAnchor.constraint(equalTo: topAnchor, constant: 36),
        ])
        // Barra di stato: al centro in basso nella schermata d'attesa, in basso a sinistra sul video.
        barraInBasso = [barra.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 14)]
        barraAlCentro = [barra.centerXAnchor.constraint(equalTo: centerXAnchor)]
        NSLayoutConstraint.activate(barraAlCentro)
    }
    required init?(coder: NSCoder) { fatalError() }

    override func layout() {
        super.layout()
        CATransaction.begin(); CATransaction.setDisableActions(true)
        schermo.strato.frame = bounds
        CATransaction.commit()
    }
    /// Animazione all'avvio. Alla fine compaiono insieme le scritte e il disegno dei goggles.
    private(set) var apertura: Apertura?
    func apri() {
        let pezzi = attesa.arrangedSubviews
        let a = Apertura(logo: pezzi[0], titolo: pezzi[1], immagine: Bundle.main.image(forResource: "logo"))
        a.frame = bounds; a.autoresizingMask = [.width, .height]
        pezzi.forEach { $0.alphaValue = 0 }
        addSubview(a)
        apertura = a
        a.avvia { [weak self] in
            guard let s = self else { return }
            s.apertura = nil
            pezzi[0].alphaValue = 1; pezzi[1].alphaValue = 1
            s.scena.accesa = !s.attesa.isHidden
            NSAnimationContext.runAnimationGroup { g in
                g.duration = 0.6
                pezzi.dropFirst(2).forEach { $0.animator().alphaValue = 1 }
            }
        }
    }
    func barraSulVideo(_ v: Bool) {
        NSLayoutConstraint.deactivate(v ? barraAlCentro : barraInBasso)
        NSLayoutConstraint.activate(v ? barraInBasso : barraAlCentro)
    }

    func spiega(_ t: String, _ a: String) {
        titolo.stringValue = t
        aiuto.attributedStringValue = NSAttributedString(string: a, attributes: [
            .paragraphStyle: aiutoStile, .font: aiuto.font!, .foregroundColor: aiuto.textColor!])
    }

    private var nascondi: DispatchWorkItem?
    func avviso(_ t: String) {
        messaggio.stringValue = "  " + t + "  "
        messaggio.isHidden = false
        nascondi?.cancel()
        let w = DispatchWorkItem { [weak self] in self?.messaggio.isHidden = true }
        nascondi = w
        DispatchQueue.main.asyncAfter(deadline: .now() + 4, execute: w)
    }
    override var acceptsFirstResponder: Bool { true }
    override func mouseDown(with e: NSEvent) { if e.clickCount == 2 { window?.toggleFullScreen(nil) } }
}

final class App: NSObject, NSApplicationDelegate {
    let rx: Ricevitore
    let schermo = Schermo()
    var finestra: NSWindow!
    var vista: Vista!
    var decoder: OpaquePointer!
    var prima = (t: adesso(), byte: 0, immagini: 0)
    var attivita: NSObjectProtocol?
    var prova: (Double, String)?
    let regUscita = Registratore(prefisso: "volo")
    let regOriginale = Registratore(prefisso: "originale")
    let regNativo = RegNativo()                  // IM-TAP: originale copiato senza ricompressione
    private var hevcIn = false                   // il flusso che arriva è H.265 (thread di decodifica)
    private var nascondiFino = 0.0               // ricollegamento chiesto: lo schermo resta sull'ultima immagine buona
    private var ricollegato = -100.0
    let regFinestra = RegFinestra()
    let replay = Replay()
    let rallenty = Rallenty()
    /// Replay in corso (rallentatore): schermo e uscite mostrano il replay, non il dal vivo.
    private var fermoSulReplay: Bool {
        var f = rallenty.attivo
        return f
    }
    let diretta = Diretta()
    private var tasti: [NSMenuItem] = []      // scorciatoie di una sola lettera: spente mentre si scrive
    private var tutti: [Registrazione] { [regUscita, regOriginale, regNativo, regFinestra.reg] }
    let syphon = iml_syphon_new("Goggles")
    var uscita: Uscita?
    var imp = Impostazioni.carica()
    private var impThread = Impostazioni.carica()       // copia per il thread di decodifica
    private let lucchettoImp = NSLock()
    var pannello: Pannello?
    var larghezzaPannello: NSLayoutConstraint?, altezzaStato: NSLayoutConstraint?
    let esterno = SchermoEsterno()
    // prove
    private var nImmagini = 0
    private var uscitaPrec: CVPixelBuffer?
    private var ultimaUscita: CVPixelBuffer?
    private let stimatoreProva = iml_stab_new(360, 270)
    private var motoIngresso: [Double] = [], motoUscita: [Double] = []
    private var ultimoMoto = Moto()

    init(ip: String, porta: UInt16, prova: (Double, String)?) {
        rx = Ricevitore(ip: ip, porta: porta)
        rx.senzaUsb = CommandLine.arguments.contains("--goggles")   // prove coi goggles finti: il cavo non si tocca
        self.prova = prova
    }

    func applicationDidFinishLaunching(_ n: Notification) {
        menu()
        vista = Vista(schermo)
        pannello = Pannello(imp) { [unowned self] n in self.cambiaImpostazioni(n) }
        pannello!.azioneRec = { [unowned self] in self.registra(nil) }
        pannello!.azioneReplay = { [unowned self] in self.salvaReplay(nil) }
        pannello!.azioneRallenty = { [unowned self] in self.rallenta(nil) }
        pannello!.azioneSchermo = { [unowned self] in self.finestra.toggleFullScreen(nil) }
        pannello!.azioneDiretta = { [unowned self] in self.vaiInDiretta() }
        pannello!.azioneChiave = { [unowned self] in _ = self.chiediChiave() }
        diretta.livello = { [unowned self] p in self.pannello?.livello(p) }
        diretta.fallitaAudio = { [unowned self] t in self.vista.avviso(t) }
        diretta.fallita = { [unowned self] t in
            self.aggiorna()
            if self.prova != nil { return print("diretta: \(t)") }
            let a = NSAlert(); a.messageText = "Cannot go live"; a.informativeText = t.prefix(1).uppercased() + t.dropFirst() + "."; a.runModal()
        }
        let contenitore = NSView(frame: NSRect(x: 0, y: 0, width: 960 + Pannello.larghezza, height: 720))
        let lato = pannello!.vista, stato = pannello!.striscia
        altezzaStato = stato.heightAnchor.constraint(equalToConstant: Pannello.altezzaStato)
        for v in [vista!, stato, lato] { v.translatesAutoresizingMaskIntoConstraints = false; contenitore.addSubview(v) }
        larghezzaPannello = lato.widthAnchor.constraint(equalToConstant: Pannello.larghezza)
        NSLayoutConstraint.activate([
            vista.leadingAnchor.constraint(equalTo: contenitore.leadingAnchor),
            vista.topAnchor.constraint(equalTo: contenitore.topAnchor),
            vista.bottomAnchor.constraint(equalTo: stato.topAnchor),
            stato.leadingAnchor.constraint(equalTo: vista.leadingAnchor),
            stato.trailingAnchor.constraint(equalTo: vista.trailingAnchor),
            stato.bottomAnchor.constraint(equalTo: contenitore.bottomAnchor),
            altezzaStato!,
            vista.trailingAnchor.constraint(equalTo: lato.leadingAnchor),
            lato.trailingAnchor.constraint(equalTo: contenitore.trailingAnchor),
            lato.topAnchor.constraint(equalTo: contenitore.topAnchor),
            lato.bottomAnchor.constraint(equalTo: contenitore.bottomAnchor),
            larghezzaPannello!,
        ])
        finestra = NSWindow(contentRect: contenitore.frame, styleMask: [.titled, .closable, .miniaturizable, .resizable],
                            backing: .buffered, defer: false)
        finestra.title = "IM-LINK Mac " + (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "")
        finestra.titlebarAppearsTransparent = true
        finestra.backgroundColor = .black
        finestra.appearance = NSAppearance(named: .darkAqua)
        finestra.collectionBehavior = .fullScreenPrimary
        finestra.contentMinSize = NSSize(width: 480 + Pannello.larghezza, height: 480)
        finestra.contentView = contenitore
        finestra.center()
        finestra.setFrameAutosaveName("IM-LINK Mac")
        if UserDefaults.standard.object(forKey: "pannello") != nil && !UserDefaults.standard.bool(forKey: "pannello") { barra(nil) }
        finestra.makeKeyAndOrderFront(nil)
        DispatchQueue.main.async { [unowned self] in self.pannello?.inCima() }
        NotificationCenter.default.addObserver(self, selector: #selector(schermiCambiati(_:)), name: NSApplication.didChangeScreenParametersNotification, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(schermiCambiati(_:)), name: NSWindow.didChangeScreenNotification, object: finestra)
        finestra.makeFirstResponder(vista)
        NSApp.activate(ignoringOtherApps: true)
        // Niente stop schermo e niente rallentamenti in secondo piano mentre si guarda il video.
        // Se macOS ha avviato l'app come lavoro "di sfondo" la mette sui core lenti: qui si chiede di toglierla.
        if getpriority(PRIO_DARWIN_PROCESS, 0) != 0 { setpriority(PRIO_DARWIN_PROCESS, 0, 0) }
        attivita = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleDisplaySleepDisabled, .latencyCritical],
                                                         reason: "video dal vivo")

        imp.mostraUscita = false
        if prova != nil { imp = impostazioniDiProva() }
        pannello?.imposta(imp)
        schermiCambiati(nil)
        uscita = Uscita()
        if uscita == nil { NSLog("uscita elaborata non disponibile (Metal)") }
        uscita?.logoErrore = { [unowned self] in
            self.vista.avviso("Logo not found: choose the image again")
            var n = self.imp; n.logoMio = false; n.logoFile = ""; n.logoNome = ""
            self.cambiaImpostazioni(n); self.pannello?.imposta(n)
        }
        uscita?.lutErrore = { [unowned self] e in
            print("LUT: \(e)")
            self.vista.avviso("LUT not loaded: \(e)")
            var n = self.imp; n.lut = ""
            self.cambiaImpostazioni(n); self.pannello?.imposta(n)
        }
        uscita?.aggiorna(imp)
        lucchettoImp.lock(); impThread = imp; lucchettoImp.unlock()
        uscita?.prodotta = { [unowned self] pb, t in self.uscitaPronta(pb, t) }
        if let i = CommandLine.arguments.firstIndex(of: "--scuoti"), i + 1 < CommandLine.arguments.count {
            uscita?.scossaProva = Double(CommandLine.arguments[i + 1]) ?? 1
        }
        if CommandLine.arguments.contains("--virate") { uscita?.panProva = 1 }
        decoder = iml_decoder_new({ ctx, pb in
            Unmanaged<App>.fromOpaque(ctx!).takeUnretainedValue().immagine(pb!)
        }, Unmanaged.passUnretained(self).toOpaque())
        guard decoder != nil else { return errore("H.264 decoding is not available.") }
        iml_decoder_set_packet_cb(decoder, { ctx, p, n in
            Unmanaged<App>.fromOpaque(ctx!).takeUnretainedValue().pacchetto(p!, Int(n))
        }, Unmanaged.passUnretained(self).toOpaque())
        // IM-TAP: dalle impostazioni oppure, nelle prove, con --imtap HOST:PORTA
        if let k = CommandLine.arguments.firstIndex(of: "--imtap") {
            rx.imtapIndirizzo = k + 1 < CommandLine.arguments.count && CommandLine.arguments[k + 1].contains(":") ? CommandLine.arguments[k + 1] : "127.0.0.1:5901"
            rx.imtap = true
        } else if prova == nil && imp.imtap { rx.imtapIndirizzo = imp.imtapIndirizzo; rx.imtap = true }
        Registratore.bitrate = rx.imtap ? 50_000_000 : 20_000_000
        rx.consuma = { [unowned self] d, salto, t in
            if salto {
                let modo = self.rx.modoDecoder
                iml_decoder_set_hevc(self.decoder, modo)   // liveview DJI H.264 software, IM-TAP hardware
                self.hevcIn = modo == 1
                iml_decoder_reset(self.decoder); self.uscita?.azzera()
            }
            self.schermo.arrivo = t
            iml_decoder_feed(self.decoder, d, Int32(d.count))
        }
        if let i = CommandLine.arguments.firstIndex(of: "--file"), i + 1 < CommandLine.arguments.count {
            let fps = CommandLine.arguments.firstIndex(of: "--fps").flatMap { Double(CommandLine.arguments[$0 + 1]) } ?? 30
            rx.daFile(CommandLine.arguments[i + 1], fps: fps)
        } else { rx.parti() }
        if (prova == nil || CommandLine.arguments.contains("--prova-apertura")) && !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion {
            vista.layoutSubtreeIfNeeded()
            vista.apri()
        }
        aggiorna()
        Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [unowned self] _ in self.aggiorna() }
        if CommandLine.arguments.contains("--registra") { DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [unowned self] in self.registra(nil) } }
        if prova != nil, let k = CommandLine.arguments.firstIndex(of: "--diretta"), k + 1 < CommandLine.arguments.count {
            diretta.audio.provaMic = CommandLine.arguments.contains("--prova-mic")
            diretta.avvia(server: CommandLine.arguments[k + 1], chiave: "prova", kbit: imp.kbit, dim: imp.formato.dimensioni, audio: imp.audio)
        }
        if let (s, cartella) = prova {
            if CommandLine.arguments.contains("--intero") { finestra.toggleFullScreen(nil) }
            if CommandLine.arguments.contains("--senza-pannello") { barra(nil) }
            if let k = CommandLine.arguments.firstIndex(of: "--prova-logo"), k + 1 < CommandLine.arguments.count { pannello?.provaLogo(URL(fileURLWithPath: CommandLine.arguments[k + 1])) }
            if CommandLine.arguments.contains("--prova-colori") { DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [unowned self] in self.pannello?.provaColori(azzera: CommandLine.arguments.contains("--azzera")) } }
            if CommandLine.arguments.contains("--hdmi-prova"), let n = NSScreen.main?.localizedName {
                var i = imp; i.hdmiSchermo = n; i.hdmiUscita = !CommandLine.arguments.contains("--hdmi-grezzo")
                imp = i; lucchettoImp.lock(); impThread = i; lucchettoImp.unlock(); uscita?.aggiorna(i); esterno.usa(n)
            }
            if let k = CommandLine.arguments.firstIndex(of: "--prova-rallenty"), k + 1 < CommandLine.arguments.count, let dopo = Double(CommandLine.arguments[k + 1]) {
                DispatchQueue.main.asyncAfter(deadline: .now() + dopo) { [unowned self] in self.rallenta(nil) }
            }
            DispatchQueue.main.asyncAfter(deadline: .now() + s) { [unowned self] in self.fineProva(cartella) }
        }
    }

    // MARK: video (thread di decodifica e dell'uscita)

    /// Ogni fotogramma intero prima della decodifica (thread di decodifica): al file originale di IM-TAP.
    func pacchetto(_ p: UnsafePointer<UInt8>, _ n: Int) {
        if regNativo.pacchetto(p, n, hevc: hevcIn, schermo.arrivo) { lucchettoImp.lock(); nascondiFino = 0; lucchettoImp.unlock() }
    }

    func immagine(_ pb: CVPixelBuffer) {
        lucchettoImp.lock(); let i = impThread; let nascondi = nascondiFino > adesso(); lucchettoImp.unlock()
        let t = schermo.arrivo
        Cadenza.segna(adesso())
        if nascondi { return }       // immagine grigia del tap e quelle costruite sopra: non si mostrano
        schermo.conta(pb)
        let lento = fermoSulReplay
        if !lento && (!i.mostraUscita || uscita == nil) { schermo.mostra(pb) }
        let hdmi = !i.hdmiSchermo.isEmpty
        if !lento && hdmi && (!i.hdmiUscita || uscita == nil) { esterno.schermo.mostra(pb) }
        regOriginale.aggiungi(pb, t)
        nImmagini += 1
        if nImmagini == 120, CommandLine.arguments.contains("--calibra") { uscita?.calibra(pb) }
        let obs = syphon.map { iml_syphon_clienti($0) > 0 } ?? false
        if obs || i.replay || lento || i.mostraUscita || (hdmi && i.hdmiUscita) || regUscita.attiva || diretta.attiva || CommandLine.arguments.contains("--uscita") {
            uscita?.nuova(pb, t)
        }
    }

    func uscitaPronta(_ pb: CVPixelBuffer, _ t: Double) {
        lucchettoImp.lock(); let i = impThread; lucchettoImp.unlock()
        if i.replay { replay.aggiungi(pb, t) }      // la memoria del replay resta sempre dal vivo
        if fermoSulReplay { return }
        if i.mostraUscita { schermo.mostra(pb) }
        if !i.hdmiSchermo.isEmpty && i.hdmiUscita { esterno.schermo.mostra(pb) }
        if let s = syphon { iml_syphon_pubblica(s, pb) }
        regUscita.aggiungi(pb, t)
        diretta.aggiungi(pb)
        if prova != nil { ultimaUscita = pb; if CommandLine.arguments.contains("--misura") { misuraMoto(pb) } }
    }

    /// Prova: quanto si muove l'uscita tra un fotogramma e l'altro (scarto dal movimento lento).
    private func misuraMoto(_ pb: CVPixelBuffer) {
        defer { uscitaPrec = pb }
        guard uscitaPrec != nil, CVPixelBufferGetWidth(pb) >= 1440, let m = Uscita.moto(pb, stimatoreProva, passo: 4) else { return }
        // "tremolio" = variazione del movimento da un fotogramma al successivo
        let d = m - ultimoMoto
        ultimoMoto = m
        motoUscita.append(hypot(d.x, d.y))
    }

    /// Prove da riga di comando: impostazioni di fabbrica più --stab N --intensita X --fisheye --campo G
    /// --zoom X --formato N --inquadra X --logo --registra-cosa N (non vengono salvate).
    func impostazioniDiProva() -> Impostazioni {
        var i = Impostazioni()
        let a = CommandLine.arguments
        func val(_ k: String) -> Double? { a.firstIndex(of: k).flatMap { $0 + 1 < a.count ? Double(a[$0 + 1]) : nil } }
        if let v = val("--stab") { i.stabilizzazione = Stabilizzazione(rawValue: Int(v)) ?? .spenta }
        if let v = val("--intensita") { i.intensita = v }
        if a.contains("--fisheye") { i.fisheye = true }
        if let v = val("--campo") { i.campoLente = v }
        if let v = val("--zoom") { i.zoom = v }
        if let v = val("--formato") { i.formato = Formato(rawValue: Int(v)) ?? .f4x3 }
        if let v = val("--inquadra") { i.inquadratura = v }
        if a.contains("--logo") { i.logo = true }
        if let v = val("--registra-cosa") { i.registra = CosaRegistrare(rawValue: Int(v)) ?? .uscita }
        if let k = a.firstIndex(of: "--lut"), k + 1 < a.count { i.lut = a[k + 1] }
        if let k = a.firstIndex(of: "--logo-file"), k + 1 < a.count { i.logoFile = a[k + 1]; i.logoNome = (a[k + 1] as NSString).lastPathComponent; i.logoMio = true; i.logo = true }
        if let v = val("--logo-dim") { i.logoDim = v }
        if let k = a.firstIndex(of: "--musica"), k + 1 < a.count { i.audio.musica = a[k + 1]; i.audio.musicaVol = 1 }
        if let v = val("--kbit") { i.kbit = Int(v) }
        if let v = val("--lut-forza") { i.lutForza = v }
        if let v = val("--luminosita") { i.luminosita = v }
        if let v = val("--contrasto") { i.contrasto = v }
        if let v = val("--saturazione") { i.saturazione = v }
        i.mostraUscita = a.contains("--mostra-uscita")
        return i
    }

    func cambiaImpostazioni(_ n: Impostazioni) {
        let prima = imp
        imp = n
        if prova == nil { imp.salva() }
        lucchettoImp.lock(); impThread = n; lucchettoImp.unlock()
        uscita?.aggiorna(n)
        if n.imtapIndirizzo != prima.imtapIndirizzo { rx.imtapIndirizzo = n.imtapIndirizzo }
        if n.imtap != prima.imtap { rx.imtap = n.imtap; Registratore.bitrate = n.imtap ? 50_000_000 : 20_000_000 }
        if n.audio != prima.audio { diretta.audioCambiato(n.audio) }
        if !n.replay && prima.replay { replay.svuota() }
        if n.hdmiSchermo != prima.hdmiSchermo { esterno.usa(n.hdmiSchermo) }
        if n.hdmiUscita != prima.hdmiUscita { esterno.schermo.strato.flush() }
        if prima.mostraUscita && !n.mostraUscita { vista.avviso("Window: raw video") }
        if !prima.mostraUscita && n.mostraUscita { vista.avviso("Window: output (OBS)") }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ s: NSApplication) -> Bool { true }

    func errore(_ t: String) {
        let a = NSAlert(); a.messageText = t; a.runModal(); NSApp.terminate(nil)
    }

    func aggiorna() {
        let s = rx.statistiche, ora = adesso(), im = schermo.immagini
        let dt = max(ora - prima.t, 0.001)
        let mbit = Double(s.byte - prima.byte) * 8 / dt / 1e6
        let fps = Double(im - prima.immagini) / dt
        prima = (ora, s.byte, im)
        let video = s.stato == .video
        // IM-TAP: il file originale aspetta un fotogramma chiave; nel flusso del drone ne arrivano
        // quasi mai, ma il tap ne manda uno a ogni nuova connessione.
        if rx.imtap && regNativo.aspettaChiave && Cadenza.fpsNoto != nil && ora - regNativo.avviata > 1.5 && ora - ricollegato > 8 {
            ricollegato = ora
            lucchettoImp.lock(); nascondiFino = ora + 4; lucchettoImp.unlock()
            rx.ricollega()
        }
        vista.attesa.isHidden = video
        if video { vista.apertura?.fine() }                 // col video già pronto l'apertura si interrompe
        vista.scena.accesa = !video && vista.apertura == nil
        vista.scena.modo = CommandLine.arguments.contains("--prova-intro") ? .cerca : s.stato == .senzaRete ? .cerca : s.via == .wifi ? .wifi : .cavo
        vista.schermo.strato.isHidden = !video
        let (colore, testo): (NSColor, String)
        switch s.stato {
        case .senzaRete where s.via == .imtap:
            (colore, testo) = (.systemRed, "IM-TAP: no stream")
            vista.spiega("Waiting for the IM-TAP stream",
                         "IM-TAP must be running on the goggles. On the USB-C cable keep the address 127.0.0.1:5901: the app runs adb forward by itself. "
                         + "On the goggles' Wi-Fi use 192.168.2.1:5901. To go back to the normal DJI video choose Video source › DJI liveview in the panel."
                         + (s.erroreUsb.isEmpty ? "" : "\n\n" + s.erroreUsb))
        case .senzaRete:
            (colore, testo) = (.systemRed, "Goggles not connected")
            vista.spiega("Connect the goggles: Wi-Fi or USB-C cable",
                         "Turn on Share Liveview on the goggles, then choose the DJI\u{2011}GOGGLES3\u{2011}… network from the Mac's Wi-Fi menu. "
                         + "Or plug in a USB-C data cable and turn on Settings › About › OTG Wired Connection to Computer. The video starts by itself."
                         + (s.erroreUsb.isEmpty ? "" : "\n\nUSB: " + s.erroreUsb))
        case .attesa:
            (colore, testo) = (giallo, "Waiting for video")
            vista.spiega("Waiting for video from the goggles…",
                         "Make sure the drone is on and DJI Fly is closed on your phone. If macOS asks for access to the local network, choose Allow.")
        case .muto:
            (colore, testo) = (giallo, "Goggles answer, but no video")
            vista.spiega("The goggles answer but send no video",
                         "Turn Share Liveview off and on again on the goggles, then reconnect the Wi-Fi.")
        case .video:
            let tot = s.persi + s.ricevuti
            let perc = tot > 0 ? Double(s.persi) * 100 / Double(tot) : 0
            colore = .systemGreen
            testo = String(format: (s.via == .usb ? "USB" : s.via == .imtap ? "IM-TAP " + s.codec : "Wi-Fi") + "   %.1f Mbit/s   %.0f fps   lost %d (%.2f%%)", locale: Locale(identifier: "en_US"),
                           mbit, fps, s.persi, perc)
                + (syphon.map { iml_syphon_clienti($0) > 0 } == true ? "   OBS ●" : "")
                + (imp.stabilizzazione != .spenta ? "   stab" : "")
        }
        vista.barraSulVideo(video)
        vista.pallino.layer?.backgroundColor = colore.cgColor
        vista.dati.stringValue = testo
        vista.barra.isHidden = pannelloVisibile
        let reg: Registrazione = tutti.first(where: \.attiva) ?? regUscita
        if reg.attiva {
            let s = Int(ora - reg.avviata)
            vista.rec.stringValue = String(format: " ● REC %d:%02d ", s / 60, s % 60)
        }
        let dir = diretta.stato
        if dir.inOnda {
            let l = String(format: " ● LIVE %d:%02d ", dir.secondi / 60, dir.secondi % 60)
            vista.rec.stringValue = reg.attiva ? vista.rec.stringValue + "  " + l : l
        }
        vista.rec.isHidden = !reg.attiva && !dir.inOnda
        pannello?.diretta(dir)
        pannello?.registrazione(reg.attiva ? Int(ora - reg.avviata) : nil)
        var d = DatiLink()
        d.colore = colore; d.video = video
        d.stato = [.senzaRete: "Not connected", .attesa: "Waiting for video", .muto: "No video", .video: "Connected"][s.stato] ?? ""
        if s.stato != .senzaRete { d.stato += s.via == .usb ? " · USB cable" : s.via == .imtap ? " · IM-TAP " + s.codec : " · Wi-Fi" }
        d.mbit = mbit; d.fps = fps; d.ricevuti = s.ricevuti; d.persi = s.persi; d.salti = s.salti
        d.ritardoMs = schermo.ritardoRecente * 1000
        d.obs = syphon.map { iml_syphon_clienti($0) > 0 } ?? false
        d.replaySec = imp.replay ? replay.durata : 0
        d.stabMs = uscita?.msAnalisi ?? 0
        d.diretta = dir.inOnda ? String(format: "%.1f Mb/s", dir.mbit) : dir.attiva ? "…" : "off"
        pannello?.dati(d)
        if prova != nil { FileHandle.standardError.write("\(testo)   salti \(s.salti)   coda USB piena \(rx.scartiUsb)\n".data(using: .utf8)!) }
    }

    // MARK: menu

    var pannelloVisibile: Bool { (larghezzaPannello?.constant ?? 0) > 0 }

    /// Tasto D: mostra/nasconde il pannello laterale (senza pannello i dati restano in basso sul video).
    @objc func barra(_ s: Any?) {
        let vis = !pannelloVisibile
        larghezzaPannello?.constant = vis ? Pannello.larghezza : 0
        pannello?.vista.isHidden = !vis
        altezzaStato?.constant = vis ? Pannello.altezzaStato : 0
        pannello?.striscia.isHidden = !vis
        if prova == nil { UserDefaults.standard.set(vis, forKey: "pannello") }   // le prove non cambiano le tue scelte
        if s != nil, !finestra.styleMask.contains(.fullScreen) {
            // la finestra si allarga o si stringe, il video resta della stessa misura
            var f = finestra.frame
            let h = vis ? Pannello.altezzaStato : -Pannello.altezzaStato
            f.size.width += vis ? Pannello.larghezza : -Pannello.larghezza
            f.size.height += h; f.origin.y -= h
            finestra.setFrame(f, display: true, animate: false)
        }
        vista.barra.isHidden = vis
    }

    @objc func registra(_ s: Any?) {
        if tutti.contains(where: \.attiva) {
            regFinestra.ferma()
            for reg in tutti where reg.attiva {
                reg.ferma { [unowned self] u in
                    self.aggiorna()
                    if let u = u { self.vista.avviso("Saved: \(u.lastPathComponent)") }
                }
            }
        } else {
            var regs: [Registrazione] = []
            if imp.registra == .uscita || imp.registra == .entrambi { regs.append(regUscita) }
            if imp.registra == .originale || imp.registra == .entrambi { regs.append(rx.imtap ? regNativo : regOriginale) }
            var avvii = regs.map { r in { r.avvia() } }
            if imp.registra == .finestra { avvii.append { [unowned self] in self.regFinestra.avvia(self.finestra) } }
            for avvia in avvii {
                if let e = avvia() {
                    if prova != nil { print("registrazione non partita: \(e)"); continue }
                    let a = NSAlert(); a.messageText = "Cannot start recording"; a.informativeText = e; a.runModal()
                }
            }
        }
        aggiorna()
    }

    // MARK: diretta

    /// Nome nel Portachiavi per il servizio scelto.
    private var contoChiave: String { Servizio.tutti[imp.servizio].nome }

    func vaiInDiretta() {
        if diretta.attiva {
            let a = NSAlert(); a.messageText = "End the live stream?"
            a.addButton(withTitle: "End live"); a.addButton(withTitle: "Keep streaming")
            if a.runModal() == .alertFirstButtonReturn { diretta.ferma(); DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { self.aggiorna() } }
            return
        }
        let s = Servizio.tutti[imp.servizio]
        var chiave = Portachiavi.leggi(contoChiave) ?? ""
        if chiave.isEmpty || (s.server.isEmpty && imp.serverMio.isEmpty) {
            guard chiediChiave(), let c = Portachiavi.leggi(contoChiave) else { return }
            chiave = c
        }
        let a = NSAlert(); a.messageText = "Go live on \(s.nome)?"
        let micNome = imp.audio.mic.isEmpty ? nil : Audio.microfoni().first { $0.0 == imp.audio.mic }?.1
        let musica = imp.audio.musica.isEmpty ? nil : (imp.audio.musica as NSString).lastPathComponent
        a.informativeText = "Your video will be sent out, with the settings in this panel.\n\nMicrophone: \(micNome ?? "off")\nMusic: \(musica ?? "off")"
        a.addButton(withTitle: "Go live"); a.addButton(withTitle: "Cancel")
        guard a.runModal() == .alertFirstButtonReturn else { return }
        diretta.avvia(server: s.server.isEmpty ? imp.serverMio : s.server, chiave: chiave, kbit: imp.kbit, dim: imp.formato.dimensioni, audio: imp.audio)
        aggiorna()
    }

    /// Chiede la chiave (e il server, se Custom). Vero se è stata salvata.
    func chiediChiave() -> Bool {
        let s = Servizio.tutti[imp.servizio]
        let a = NSAlert(); a.messageText = "\(s.nome): stream key"
        a.informativeText = "Copy it from the live page of \(s.server.isEmpty ? "your service" : s.nome) and paste it here. It is kept in this Mac's Keychain. Never show it to anyone."
        let chiave = NSSecureTextField(frame: NSRect(x: 0, y: 0, width: 320, height: 24)); chiave.placeholderString = "Stream key"
        let server = NSTextField(frame: NSRect(x: 0, y: 32, width: 320, height: 24)); server.placeholderString = "rtmp://server/app"
        server.stringValue = imp.serverMio
        let v = NSView(frame: NSRect(x: 0, y: 0, width: 320, height: s.server.isEmpty ? 56 : 24))
        v.addSubview(chiave); if s.server.isEmpty { v.addSubview(server) }
        a.accessoryView = v
        a.addButton(withTitle: "Save"); a.addButton(withTitle: "Cancel")
        a.window.initialFirstResponder = s.server.isEmpty ? server : chiave
        let lettere = tasti.map(\.keyEquivalent)
        tasti.forEach { $0.keyEquivalent = "" }
        defer { for (m, l) in zip(tasti, lettere) { m.keyEquivalent = l } }
        guard a.runModal() == .alertFirstButtonReturn else { return false }
        let k = chiave.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        if s.server.isEmpty {
            var n = imp; n.serverMio = server.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
            cambiaImpostazioni(n); pannello?.imposta(n)
            if n.serverMio.isEmpty { return false }
        }
        if k.isEmpty { return !(Portachiavi.leggi(contoChiave) ?? "").isEmpty }
        if Portachiavi.scrivi(contoChiave, k) { vista.avviso("Stream key saved"); return true }
        vista.avviso("Stream key not saved")
        return false
    }

    @objc func salvaReplay(_ s: Any?) {
        guard imp.replay else { return vista.avviso("Replay is off: turn it on in Settings (Cmd+,)") }
        vista.avviso("Saving the last \(Int(min(Replay.secondi, replay.durata.rounded()))) s…")
        replay.salva { [unowned self] u, e in
            self.vista.avviso(u.map { "Replay saved: \($0.lastPathComponent)" } ?? (e ?? "Replay not saved"))
            if let u = u, self.prova != nil { print("replay: \(u.path)") }
        }
    }

    /// Tasto M: replay al rallentatore degli ultimi 10 s su finestra, OBS, diretta e registrazione dell'uscita.
    @objc func rallenta(_ s: Any?) {
        guard imp.replay else { return vista.avviso("Slow-mo needs Replay: turn it on in Settings (Cmd+,)") }
        if rallenty.attivo { rallenty.ferma(); return }
        let pezzi = replay.ultimi(Rallenty.secondi)
        guard pezzi.count > 10 else { return vista.avviso("Nothing to replay yet") }
        let fps = Double(Cadenza.fps ?? 30)
        let f = Rallenty.fattore(fps)
        vista.avviso(String(format: "SLOW-MO %.0f× (%.0f → %.0f fps)  ·  M = back to live", f, fps, fps / f))
        lucchettoImp.lock(); let i = impThread; lucchettoImp.unlock()
        let inizio = adesso()
        rallenty.avvia(pezzi, fattore: f, mostra: { [unowned self] pb in
            self.schermo.mostra(pb)
            if !i.hdmiSchermo.isEmpty { self.esterno.schermo.mostra(pb) }
            if let s = self.syphon { iml_syphon_pubblica(s, pb) }
            self.regUscita.aggiungi(pb, adesso())
            self.diretta.aggiungi(pb)
        }, fine: { [unowned self] n in
            let d = adesso() - inizio
            self.vista.avviso("Live")
            if self.prova != nil { print(String(format: "rallentatore: %d immagini in %.1f s (%.1f fps mostrati), fattore %.0f, sorgente %.0f fps", n, d, Double(n) / max(d, 0.001), f, fps)) }
        })
    }





    @objc func mostraUscita(_ s: Any?) {
        var n = imp; n.mostraUscita.toggle()
        cambiaImpostazioni(n)
        pannello?.imposta(imp)
    }

    @objc func impostazioni(_ s: Any?) { if !pannelloVisibile { barra(s) } }

    /// Elenco schermi per l'HDMI: tutti tranne quello dove sta la finestra con gli strumenti.
    @objc func schermiCambiati(_ n: Any?) {
        let mio = finestra.screen?.localizedName
        pannello?.schermi(NSScreen.screens.map(\.localizedName).filter { $0 != mio })
        esterno.usa(imp.hdmiSchermo == mio ? "" : imp.hdmiSchermo)
    }

    @objc func apriCartella(_ s: Any?) {
        try? FileManager.default.createDirectory(at: Registratore.cartella, withIntermediateDirectories: true)
        NSWorkspace.shared.open(Registratore.cartella)
    }

    func applicationShouldTerminate(_ s: NSApplication) -> NSApplication.TerminateReply {
        regFinestra.ferma()
        diretta.ferma()
        let attivi = tutti.filter(\.attiva)
        guard !attivi.isEmpty else { return .terminateNow }
        var restano = attivi.count
        for r in attivi { r.ferma { _ in restano -= 1; if restano == 0 { NSApp.reply(toApplicationShouldTerminate: true) } } }
        return .terminateLater
    }

    func menu() {
        let m = NSMenu()
        let a = NSMenuItem(); m.addItem(a)
        a.submenu = NSMenu()
        a.submenu!.addItem(withTitle: "About IM-LINK Mac", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: "")
        a.submenu!.addItem(.separator())
        let im = a.submenu!.addItem(withTitle: "Show Panel", action: #selector(impostazioni(_:)), keyEquivalent: ",")
        im.target = self
        a.submenu!.addItem(.separator())
        a.submenu!.addItem(withTitle: "Hide IM-LINK Mac", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        a.submenu!.addItem(.separator())
        a.submenu!.addItem(withTitle: "Quit IM-LINK Mac", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let v = NSMenuItem(); m.addItem(v)
        v.submenu = NSMenu(title: "View")
        let f = v.submenu!.addItem(withTitle: "Full Screen", action: #selector(NSWindow.toggleFullScreen(_:)), keyEquivalent: "f")
        f.keyEquivalentModifierMask = []
        let b = v.submenu!.addItem(withTitle: "Show/Hide Panel", action: #selector(barra(_:)), keyEquivalent: "d")
        b.keyEquivalentModifierMask = []
        b.target = self
        let u = v.submenu!.addItem(withTitle: "Show Output (OBS) / Raw Video", action: #selector(mostraUscita(_:)), keyEquivalent: "u")
        u.keyEquivalentModifierMask = []
        u.target = self
        // Serve per Cmd+V quando si incolla la chiave della diretta.
        let ed = NSMenuItem(); m.insertItem(ed, at: 1)
        ed.submenu = NSMenu(title: "Edit")
        ed.submenu!.addItem(withTitle: "Cut", action: #selector(NSText.cut(_:)), keyEquivalent: "x")
        ed.submenu!.addItem(withTitle: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
        ed.submenu!.addItem(withTitle: "Paste", action: #selector(NSText.paste(_:)), keyEquivalent: "v")
        ed.submenu!.addItem(withTitle: "Select All", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
        let rg = NSMenuItem(); m.addItem(rg)
        rg.submenu = NSMenu(title: "Record")
        let r = rg.submenu!.addItem(withTitle: "Start/Stop Recording", action: #selector(registra(_:)), keyEquivalent: "r")
        r.keyEquivalentModifierMask = []
        r.target = self
        let sv = rg.submenu!.addItem(withTitle: "Save Replay (last 30 s)", action: #selector(salvaReplay(_:)), keyEquivalent: "s")
        sv.keyEquivalentModifierMask = []
        sv.target = self
        let sm = rg.submenu!.addItem(withTitle: "Slow-mo Replay (last 10 s)", action: #selector(rallenta(_:)), keyEquivalent: "m")
        sm.keyEquivalentModifierMask = []
        sm.target = self
        let c = rg.submenu!.addItem(withTitle: "Open Recordings Folder", action: #selector(apriCartella(_:)), keyEquivalent: "")
        c.target = self
        tasti = [f, b, u, r, sv, sm]
        NSApp.mainMenu = m
    }

    // MARK: prova automatica

    func fineProva(_ cartella: String) {
        let (pb, r) = schermo.perProva()
        let o = r.sorted()
        if !o.isEmpty {
            print(String(format: "immagini %d, dal pacchetto allo schermo: mediana %.1f ms, 95%% %.1f ms, max %.1f ms",
                         o.count, o[o.count / 2] * 1000, o[o.count * 95 / 100] * 1000, o.last! * 1000))
        }
        func salva(_ rep: NSBitmapImageRep, _ nome: String) {
            try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: cartella + "/" + nome))
        }
        if let pb = pb, let cg = CIContext().createCGImage(CIImage(cvPixelBuffer: pb), from: CGRect(x: 0, y: 0, width: CVPixelBufferGetWidth(pb), height: CVPixelBufferGetHeight(pb))) {
            salva(NSBitmapImageRep(cgImage: cg), "video.png")
        }
        if let pb = ultimaUscita, let cg = CIContext().createCGImage(CIImage(cvPixelBuffer: pb), from: CGRect(x: 0, y: 0, width: CVPixelBufferGetWidth(pb), height: CVPixelBufferGetHeight(pb))) {
            salva(NSBitmapImageRep(cgImage: cg), "uscita.png")
        }
        // La finestra com'è davvero sullo schermo, video compreso (per le proprie finestre non serve permesso).
        if let cg = CGWindowListCreateImage(.null, .optionIncludingWindow, CGWindowID(finestra.windowNumber), .boundsIgnoreFraming) {
            salva(NSBitmapImageRep(cgImage: cg), "finestra.png")
        }
        if let n = esterno.numeroFinestra, let cg = CGWindowListCreateImage(.null, .optionIncludingWindow, CGWindowID(n), .boundsIgnoreFraming) {
            salva(NSBitmapImageRep(cgImage: cg), "hdmi.png")
        }
        print("stato dello strato video: \(schermo.strato.status.rawValue) (1 = in riproduzione)")
        if let u = uscita { print(String(format: "analisi movimento: %.1f ms per immagine", u.msAnalisi)) }
        let mu = motoUscita.sorted()
        if !mu.isEmpty { print(String(format: "tremolio uscita: mediana %.4f, 90%% %.4f (unità: mezza altezza)", mu[mu.count / 2], mu[mu.count * 9 / 10])) }
        if CommandLine.arguments.contains("--salva-replay") {
            replay.salva { u, e in print("replay: \(u?.path ?? e ?? "?")"); self.chiudiProva() }
        } else { chiudiProva() }
    }

    func chiudiProva() {
        regFinestra.ferma()
        let attivi = tutti.filter(\.attiva)
        if attivi.isEmpty { exit(0) }
        var restano = attivi.count
        for r in attivi {
            r.ferma { u in
                if let u = u { print("registrazione: \(u.path)  scartate \(r.scartate)") }
                restano -= 1; if restano == 0 { exit(0) }
            }
        }
    }
}

var ip = "192.168.2.1", porta: UInt16 = 9003
var prova: (Double, String)?
let arg = CommandLine.arguments
if let i = arg.firstIndex(of: "--goggles"), i + 1 < arg.count {
    let p = arg[i + 1].split(separator: ":")
    ip = String(p[0])
    if p.count > 1, let n = UInt16(p[1]) { porta = n }
}
if let i = arg.firstIndex(of: "--prova"), i + 2 < arg.count { prova = (Double(arg[i + 1]) ?? 10, arg[i + 2]) }
let app = NSApplication.shared
app.setActivationPolicy(.regular)
let delegato = App(ip: ip, porta: porta, prova: prova)
app.delegate = delegato
app.run()
