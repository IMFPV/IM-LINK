// Uscita elaborata (per OBS, registrazione e replay): un solo passaggio sulla GPU fa
// formato/inquadratura, zoom, correzione fisheye, stabilizzazione e logo, da NV12 a BGRA.
// La stabilizzazione stima il movimento tra un'immagine e la successiva (stab.c, nessun giroscopio
// nel flusso) e lo liscia: "subito" senza ritardo (livello + velocità), "morbida" guardando avanti
// (fino a 0,22 s, solo sull'uscita, retta pesata su passato e futuro). Dal 16 dic 2026, provata con
// mac/banco. La correzione è una rotazione 3D della camera, non uno spostamento piatto; lo zoom no.
import AppKit
import Metal
import MetalKit
import CoreVideo

private let sorgenteShader = """
#include <metal_stdlib>
using namespace metal;
// p[0] = uscita L,A, sorgente L,A
// p[1] = mezza altezza finestra, spostamento x, fisheye 0/1, mezzo campo diagonale lente (rad)
// p[2], p[5], p[6] = righe della rotazione 3D della camera (stabilizzazione), applicata al raggio (q*T, 1)
// p[3] = T (tangente del bordo verticale), range pieno 0/1, logo 0/1
// p[4] = logo: centro x,y e mezza larghezza, mezza altezza (px)
// p[7] = LUT: forza (0 = spenta), lato N;  p[8], p[9] = minimo e massimo d'ingresso
// p[10] = luminosità (0 = com'è), contrasto e saturazione (1 = com'è); prima della LUT
kernel void elabora(texture2d<float> Y [[texture(0)]], texture2d<float> C [[texture(1)]],
                    texture2d<float> L [[texture(2)]], texture2d<float, access::write> O [[texture(3)]],
                    texture3d<float> U [[texture(4)]],
                    constant float4 *p [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {
    float2 osz = p[0].xy, isz = p[0].zw;
    if (float(g.x) >= osz.x || float(g.y) >= osz.y) return;
    float2 q = (float2(g) + 0.5 - osz * 0.5) / (osz.y * 0.5) * p[1].x;
    q.x += p[1].y;
    float T = p[3].x;
    float3 raggio = float3(q * T, 1.0);
    float3 v = float3(dot(p[2].xyz, raggio), dot(p[5].xyz, raggio), dot(p[6].xyz, raggio));
    float2 r = v.z > 1e-3 ? v.xy / (v.z * T) : float2(1e4);
    float2 s = r;
    if (p[1].z > 0.5) {
        float lr = length(r);
        float th = atan(lr * p[3].x);
        s = lr > 1e-6 ? r / lr * (th / p[1].w * (5.0 / 3.0)) : float2(0.0);
    }
    float2 px = s * (isz.y * 0.5) + isz * 0.5;
    float3 rgb = float3(0.0);
    if (px.x >= 0.0 && px.y >= 0.0 && px.x < isz.x && px.y < isz.y) {
        constexpr sampler sp(filter::linear, address::clamp_to_edge, coord::pixel);
        float y = Y.sample(sp, px).r;
        float2 c = C.sample(sp, px * 0.5).rg - 128.0 / 255.0;
        if (p[3].y < 0.5) { y = (y - 16.0 / 255.0) * (255.0 / 219.0); c *= 255.0 / 224.0; }
        rgb = float3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x);
        rgb = (rgb - 0.5) * p[10].y + 0.5 + p[10].x;
        rgb = mix(float3(dot(rgb, float3(0.2126, 0.7152, 0.0722))), rgb, p[10].z);
    }
    if (p[7].x > 0.0) {
        constexpr sampler su(filter::linear, address::clamp_to_edge);
        float3 in = saturate(rgb);
        float3 q3 = saturate((in - p[8].xyz) / (p[9].xyz - p[8].xyz));
        rgb = mix(in, U.sample(su, (q3 * (p[7].y - 1.0) + 0.5) / p[7].y).rgb, p[7].x);
    }
    if (p[3].z > 0.5) {
        float2 d = float2(g) + 0.5 - p[4].xy;
        float2 m = p[4].zw;
        if (abs(d.x) < m.x && abs(d.y) < m.y) {
            constexpr sampler sn(filter::linear, mip_filter::linear, address::clamp_to_edge);
            float lod = max(0.0, log2(float(L.get_width()) / (2.0 * m.x)));
            float4 lg = L.sample(sn, d / m * 0.5 + 0.5, level(lod));   // colori già moltiplicati per la trasparenza
            rgb = saturate(rgb) * (1.0 - lg.a) + lg.rgb;
        }
    }
    O.write(float4(saturate(rgb), 1.0), g);
}
"""

/// Movimento tra due immagini, in unità di mezza altezza del sorgente (y verso il basso).
struct Moto { var x = 0.0, y = 0.0, a = 0.0, s = 0.0
    static func + (l: Moto, r: Moto) -> Moto { Moto(x: l.x + r.x, y: l.y + r.y, a: l.a + r.a, s: l.s + r.s) }
    static func - (l: Moto, r: Moto) -> Moto { Moto(x: l.x - r.x, y: l.y - r.y, a: l.a - r.a, s: l.s - r.s) }
    static func * (l: Moto, k: Double) -> Moto { Moto(x: l.x * k, y: l.y * k, a: l.a * k, s: l.s * k) }
}

final class Uscita {
    let dispositivo: MTLDevice
    private let codaGPU: MTLCommandQueue
    private let pipeline: MTLComputePipelineState
    private var cache: CVMetalTextureCache?
    private var logo: MTLTexture?                // solo dalla coda dell'uscita
    private var logoFile = ""                    // solo dal thread principale; vuoto = IMFPV
    var logoErrore: (() -> Void)?                // sul thread principale
    // LUT 3D (colore): letta su una coda a parte, usata solo dalla coda dell'uscita
    private struct Lut { let t: MTLTexture; let n: Int; let mn: SIMD3<Float>; let mx: SIMD3<Float> }
    private var lut: Lut?
    private var lutFile = ""                     // solo dal thread principale
    private let codaLut = DispatchQueue(label: "lut", qos: .userInitiated)
    var lutErrore: ((String) -> Void)?           // sul thread principale
    private let coda = DispatchQueue(label: "uscita", qos: .userInteractive)
    private var inCoda = 0                       // protetto da lucchetto
    private let lucchetto = NSLock()
    private var imp = Impostazioni()             // copia usata dalla coda
    private var nuoveImp: Impostazioni?

    private var pool: CVPixelBufferPool?, poolDim = (0, 0)
    private var poolAnalisi: CVPixelBufferPool?
    private let stimatore = iml_stab_new(320, 240)

    // stabilizzazione
    private var percorso = Moto()                // posizione accumulata della camera
    private var attesa: [(CVPixelBuffer, Double, Moto, Moto)] = []   // per "morbida": immagine, tempo, percorso, scossa
    // "subito": lisciamento doppio esponenziale (livello + velocità della camera)
    private var livelloCam = Moto(), velCam = Moto(), occupato = 0.0, camPronta = false
    // "morbida": percorso delle ultime immagini e larghezza di lisciamento scelta per quelle mostrate
    private var storia: [Moto] = [], scelte: [Int] = [], scelta = 0.0
    private var tPrec = 0.0, dtMedio = 1.0 / 60   // intervallo vero tra le immagini
    /// Solo prove: aggiunge un tremolio noto (8–17 Hz, come le vibrazioni di un drone) prima di stabilizzare.
    var scossaProva = 0.0
    var panProva = 0.0       // solo prove: virate lente (movimento voluto)
    private var nFot = 0
    private(set) var msAnalisi = 0.0

    private lazy var lutVuota: MTLTexture? = {
        let td = MTLTextureDescriptor()
        td.textureType = .type3D; td.pixelFormat = .rgba16Float; td.width = 1; td.height = 1; td.depth = 1
        return dispositivo.makeTexture(descriptor: td)
    }()

    /// Riceve ogni immagine d'uscita (BGRA) col tempo d'arrivo del fotogramma originale.
    var prodotta: ((CVPixelBuffer, Double) -> Void)?

    init?() {
        guard let d = MTLCreateSystemDefaultDevice(), let q = d.makeCommandQueue() else { return nil }
        do {
            let lib = try d.makeLibrary(source: sorgenteShader, options: nil)
            pipeline = try d.makeComputePipelineState(function: lib.makeFunction(name: "elabora")!)
        } catch {
            NSLog("shader: %@", "\(error)"); return nil
        }
        dispositivo = d; codaGPU = q
        CVMetalTextureCacheCreate(nil, nil, d, nil, &cache)
        logo = logoImfpv()
        if logo == nil {   // senza logo nel pacchetto (prove da riga di comando): 1 pixel giallo
            let t = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: 1, height: 1, mipmapped: false)
            logo = d.makeTexture(descriptor: t)
            var c: [UInt8] = [0xfe, 0xd4, 0x01, 0xff]
            logo?.replace(region: MTLRegionMake2D(0, 0, 1, 1), mipmapLevel: 0, withBytes: &c, bytesPerRow: 4)
        }
    }

    private func logoImfpv() -> MTLTexture? {
        Bundle.main.url(forResource: "logo", withExtension: "jpg").flatMap { NSImage(contentsOf: $0) }
            .flatMap { Uscita.disegnaLogo($0, tondo: true) }.flatMap { textureLogo($0) }
    }

    /// Ridisegna un'immagine qualsiasi (PNG, JPG, SVG…) entro 512 px, tenendo proporzioni e trasparenza.
    static func disegnaLogo(_ img: NSImage, tondo: Bool) -> CGContext? {
        guard img.size.width > 0, img.size.height > 0 else { return nil }
        let k = 512 / max(img.size.width, img.size.height)
        let w = max(1, Int((img.size.width * k).rounded())), h = max(1, Int((img.size.height * k).rounded()))
        guard let c = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        let r = CGRect(x: 0, y: 0, width: w, height: h)
        c.interpolationQuality = .high
        if tondo { c.addEllipse(in: r); c.clip() }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(cgContext: c, flipped: false)
        img.draw(in: r, from: .zero, operation: .sourceOver, fraction: 1)
        NSGraphicsContext.restoreGraphicsState()
        return c
    }

    private func textureLogo(_ c: CGContext) -> MTLTexture? {
        let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: c.width, height: c.height, mipmapped: true)
        guard let dati = c.data, let t = dispositivo.makeTexture(descriptor: td),
              let cb = codaGPU.makeCommandBuffer(), let b = cb.makeBlitCommandEncoder() else { return nil }
        t.replace(region: MTLRegionMake2D(0, 0, c.width, c.height), mipmapLevel: 0, withBytes: dati, bytesPerRow: c.bytesPerRow)
        if t.mipmapLevelCount > 1 { b.generateMipmaps(for: t) }
        b.endEncoding(); cb.commit(); cb.waitUntilCompleted()
        return t
    }

    private func caricaLogo(_ file: String) {
        codaLut.async { [self] in
            let t = file.isEmpty ? logoImfpv()
                : NSImage(contentsOfFile: file).flatMap { Uscita.disegnaLogo($0, tondo: false) }.flatMap { textureLogo($0) }
            if let t = t { coda.async { self.logo = t } }
            else { DispatchQueue.main.async { self.logoErrore?() } }
        }
    }

    func aggiorna(_ i: Impostazioni) {
        lucchetto.lock(); nuoveImp = i; lucchetto.unlock()
        let lf = i.logoMio ? i.logoFile : ""
        if lf != logoFile { logoFile = lf; caricaLogo(lf) }
        if i.lut != lutFile { lutFile = i.lut; caricaLut(i.lut) }
    }

    private func caricaLut(_ file: String) {
        codaLut.async { [self] in
            var nuova: Lut?
            if !file.isEmpty {
                var n: Int32 = 0
                var mn = [Float](repeating: 0, count: 3), mx = [Float](repeating: 1, count: 3), err = [CChar](repeating: 0, count: 128)
                if let d = iml_lut_leggi(file, &n, &mn, &mx, &err, 128) {
                    let N = Int(n)
                    let td = MTLTextureDescriptor()
                    td.textureType = .type3D; td.pixelFormat = .rgba16Float
                    td.width = N; td.height = N; td.depth = N; td.usage = .shaderRead
                    if let t = dispositivo.makeTexture(descriptor: td) {
                        t.replace(region: MTLRegionMake3D(0, 0, 0, N, N, N), mipmapLevel: 0, slice: 0, withBytes: d,
                                  bytesPerRow: N * 8, bytesPerImage: N * N * 8)
                        nuova = Lut(t: t, n: N, mn: SIMD3(mn[0], mn[1], mn[2]), mx: SIMD3(mx[0], mx[1], mx[2]))
                    }
                    free(d)
                } else {
                    let e = String(cString: err)
                    DispatchQueue.main.async { self.lutErrore?(e) }
                }
            }
            coda.async { self.lut = nuova }
        }
    }

    /// Dal thread di decodifica: non blocca, scarta se la GPU è indietro.
    func nuova(_ pb: CVPixelBuffer, _ t: Double) {
        lucchetto.lock()
        if inCoda >= 2 { lucchetto.unlock(); return }
        inCoda += 1
        lucchetto.unlock()
        coda.async { [self] in
            elabora(pb, t)
            lucchetto.lock(); inCoda -= 1; lucchetto.unlock()
        }
    }

    /// Da chiamare quando il flusso salta (nuova sessione, pacchetti persi a raffica).
    func azzera() { coda.async { [self] in iml_stab_reset(stimatore); azzeraFiltri(); tPrec = 0 } }

    private func azzeraFiltri() {
        attesa.removeAll(); storia.removeAll(); scelte.removeAll(); scelta = 0; camPronta = false
    }

    // MARK: lavoro sulla coda

    private func elabora(_ pb: CVPixelBuffer, _ t: Double) {
        lucchetto.lock()
        if let n = nuoveImp {
            if n.stabilizzazione != imp.stabilizzazione || n.fisheye != imp.fisheye || n.campoLente != imp.campoLente {
                iml_stab_reset(stimatore); azzeraFiltri()
            }
            imp = n; nuoveImp = nil
        }
        lucchetto.unlock()

        nFot += 1
        let f = Double(nFot) / 60
        let k = scossaProva
        let sc = Moto(x: k * (0.012 * sin(2 * .pi * 9 * f) + 0.007 * sin(2 * .pi * 15.3 * f + 1)),
                      y: k * (0.010 * sin(2 * .pi * 11.7 * f + 2) + 0.006 * sin(2 * .pi * 8.1 * f)),
                      a: k * 0.006 * sin(2 * .pi * 13.1 * f + 0.5), s: 0)
            + Moto(x: panProva * 0.25 * sin(2 * .pi * 0.25 * f), a: panProva * 0.15 * sin(2 * .pi * 0.17 * f))
        guard imp.stabilizzazione != .spenta else { return disegna(pb, t, sc) }
        iml_stab_lente(stimatore, tan(imp.campoLente / 2 * .pi / 180 * 0.6), 1)
        let m = misura(pb, sc)
        percorso = percorso + m
        if tPrec > 0 { dtMedio += (min(1.0 / 15, max(1.0 / 120, t - tPrec)) - dtMedio) * 0.05 }
        tPrec = t
        let (lim, _) = margini()
        let L = limiti(lim)
        let q = imp.intensita
        // Provato su voli registrati con mac/banco (stesse formule): rispetto al vecchio filtro passa-basso
        // le virate e il volo dritto non restano indietro, quindi il margine resta libero per il tremolio.
        // Lo zoom non si corregge: in FPV viene dal volo in avanti (la scena si allarga), non da una scossa.
        if imp.stabilizzazione == .morbida {
            // "Morbida": si mostra l'immagine di D fotogrammi prima, e il movimento voluto è una retta ai
            // minimi quadrati pesata sul passato e su quei D fotogrammi futuri: una virata resta dritta e
            // senza ritardo, il tremolio si media su molte immagini.
            let anticipo = 0.08 + 0.14 * q                                  // s (max 0,22)
            let D = Int((anticipo / dtMedio).rounded())
            let sg0 = (0.12 + 0.30 * q) / dtMedio                           // larghezza della campana (immagini)
            let Kmax = Int((2.5 * sg0).rounded(.up))
            attesa.append((pb, t, percorso, sc))
            if attesa.count > D + 1 { attesa.removeFirst(attesa.count - (D + 1)) }
            storia.append(percorso)
            if storia.count > Kmax + D + 1 { storia.removeFirst(storia.count - (Kmax + D + 1)) }
            guard attesa.count > D else { return }
            let i = storia.count - 1 - D
            // Più larghezze, dalla più morbida alla più stretta: si usa la più morbida che non porta
            // la correzione oltre il 70% del margine; si stringe subito, si riallarga piano.
            let frazioni = [1, 0.75, 0.55, 0.4, 0.28, 0.2]
            var cs: [Moto] = []
            var lv = frazioni.count - 1
            for (f, fr) in frazioni.enumerated() {
                let c = rettaCentrata(i, D, sg0 * fr)
                cs.append(c)
                if occupazione(c, L) <= 0.7 { lv = f; break }
            }
            scelte.append(lv)
            if scelte.count > D + 1 { scelte.removeFirst(scelte.count - (D + 1)) }
            let m = Double(scelte.max() ?? 0)
            scelta += (m - scelta) * (m > scelta ? 0.5 : 1 - exp(-dtMedio / 0.25))
            var f0 = Int(scelta), fr = scelta - Double(f0)
            if f0 >= frazioni.count - 1 { f0 = frazioni.count - 2; fr = 1 }
            while cs.count <= f0 + 1 { cs.append(rettaCentrata(i, D, sg0 * frazioni[cs.count])) }
            let c = cs[f0] * (1 - fr) + cs[f0 + 1] * fr
            disegna(attesa[0].0, attesa[0].1, limita(c, L) + attesa[0].3)
        } else {
            // "Subito": lisciamento doppio esponenziale (Brown, livello + velocità). Segue una virata a
            // velocità costante senza restare indietro. Se la correzione resta a lungo vicina al bordo,
            // il filtro diventa più svelto (deciso sulla parte lenta, non sul tremolio).
            if !camPronta { livelloCam = percorso; velCam = Moto(); occupato = 0; camPronta = true }
            let tau = 0.08 + 0.20 * q
            let previsto = livelloCam + velCam * dtMedio
            var e = percorso - previsto
            e.s = 0
            occupato += (occupazione(e, L) - occupato) * (1 - exp(-dtMedio / 0.12))
            let te = tau * (1 - 0.5 * min(1, max(0, (occupato - 0.45) / 0.55)))
            let th = exp(-dtMedio / te)
            livelloCam = previsto + e * (1 - th * th)
            velCam = velCam + e * ((1 - th) * (1 - th) / dtMedio)
            var c = percorso - livelloCam
            c.s = 0
            disegna(pb, t, limita(c, L) + sc)
        }
    }

    /// "Morbida": correzione per l'immagine `i` di `storia` (con D immagini dopo di lei), retta pesata
    /// con campana di larghezza `sg` immagini; il futuro pesa un po' meno.
    private func rettaCentrata(_ i: Int, _ D: Int, _ sg: Double) -> Moto {
        let K = Int((2.5 * sg).rounded(.up))
        var S0 = 0.0, S1 = 0.0, S2 = 0.0, T0 = Moto(), T1 = Moto()
        for j in max(-K, -i)...D {
            let k = i + j
            guard k < storia.count else { break }
            var w = exp(-0.5 * Double(j * j) / (sg * sg))
            if j > 0 { w *= 1 - Double(j) / Double(D + 1) * 0.5 }
            let d = storia[k] - storia[i]
            let x = Double(j)
            S0 += w; S1 += w * x; S2 += w * x * x
            T0 = T0 + d * w; T1 = T1 + d * (w * x)
        }
        let det = S0 * S2 - S1 * S1
        guard det > 1e-9 else { return Moto() }
        var c = (T0 * S2 - T1 * S1) * (-1 / det)       // percorso - liscio
        c.s = 0
        return c
    }

    /// Limiti della correzione: spostamenti x, y e rollio. Margine diviso: 60% agli spostamenti,
    /// 40% al rollio, così gli angoli non escono mai insieme.
    private func limiti(_ lim: (Double, Double)) -> (x: Double, y: Double, a: Double) {
        let (_, (mezza, _)) = margini()
        let (w, h) = imp.formato.dimensioni
        let diag = mezza * sqrt(1 + pow(Double(w) / Double(h), 2))
        let ra = min(0.20, 0.4 * min(lim.0, lim.1) / max(diag, 0.1))
        return (0.6 * lim.0, 0.6 * lim.1, ra)
    }

    /// Quanto la correzione si avvicina al limite (1 = al limite), sull'asse più vicino.
    private func occupazione(_ c: Moto, _ L: (x: Double, y: Double, a: Double)) -> Double {
        max(abs(c.x) / max(L.x, 1e-6), abs(c.y) / max(L.y, 1e-6), abs(c.a) / max(L.a, 1e-6))
    }

    private func limita(_ c: Moto, _ L: (x: Double, y: Double, a: Double)) -> Moto {
        // limite morbido: lineare al centro, frena dolcemente verso il bordo
        func m(_ v: Double, _ l: Double) -> Double { l > 1e-6 ? l * tanh(v / l) : 0 }
        return Moto(x: m(c.x, L.x), y: m(c.y, L.y), a: m(c.a, L.a), s: m(c.s, 0.03))
    }

    /// Geometria della finestra d'uscita: (margini x,y per la stabilizzazione), (mezza altezza, spostamento x).
    private func margini() -> ((Double, Double), (Double, Double)) {
        let (w, h) = imp.formato.dimensioni
        let asp = Double(w) / Double(h)
        // margine riservato alla stabilizzazione, in mezze altezze del sorgente (0,10 … 0,40):
        // più Strength = più ritaglio = più movimento corretto
        let m = imp.stabilizzazione == .spenta ? 0.0 : 0.10 + 0.30 * imp.intensita
        let mezza = min(1.0 - m, (4.0 / 3 - m) / asp) / imp.zoom
        let maxSpost = max(0, 4.0 / 3 - m - asp * mezza)
        let spost = imp.inquadratura * maxSpost
        let mx = max(0, 4.0 / 3 - abs(spost) - asp * mezza) * 0.9
        let my = max(0, 1 - mezza) * 0.9
        return ((mx, my), (mezza, spost))
    }

    private func parametri(uscita: (Int, Int), sorgente: (Int, Int), mezza: Double, spost: Double,
                           c: Moto, logo: Bool, pieno: Bool, colore: Bool = false) -> [SIMD4<Float>] {
        let k = exp(c.s)
        let teta = imp.campoLente / 2 * .pi / 180
        let T = tan(teta * 0.6)                  // bordo verticale: 1/(5/3) del raggio diagonale
        // Correzione come rotazione della camera: spostamento al centro -> imbardata/beccheggio,
        // a -> rollio, s -> zoom. Con la lente larga lo spostamento piatto deformava i bordi (effetto gelatina).
        let yaw = c.x * T, pitch = c.y * T          // lo stimatore misura in angoli (stab.c)
        let (cy_, sy_) = (cos(yaw), sin(yaw)), (cp, sp) = (cos(pitch), sin(pitch)), (ca, sa) = (cos(c.a), sin(c.a))
        let Ry = [SIMD3(cy_, 0, sy_), SIMD3(0, 1, 0), SIMD3(-sy_, 0, cy_)]
        let Rx = [SIMD3(1, 0, 0), SIMD3(0, cp, sp), SIMD3(0, -sp, cp)]
        let Rz = [SIMD3(ca * k, -sa * k, 0), SIMD3(sa * k, ca * k, 0), SIMD3(0, 0, 1)]
        func per(_ A: [SIMD3<Double>], _ B: [SIMD3<Double>]) -> [SIMD3<Double>] {
            var C = [SIMD3<Double>](repeating: .zero, count: 3)
            for i in 0..<3 { for j in 0..<3 {
                var v = 0.0
                for k in 0..<3 { v += A[i][k] * B[k][j] }
                C[i][j] = v
            } }
            return C
        }
        let H = per(per(Ry, Rx), Rz)
        let corto = Double(min(uscita.0, uscita.1))
        // stessa area per ogni forma: un logo largo viene più basso, uno quadrato resta com'è
        let R = corto * 0.09 * imp.logoDim, marg = corto * 0.03
        let forma = sqrt(Double(self.logo?.width ?? 1) / Double(self.logo?.height ?? 1))
        let entra = min(1, (Double(uscita.0) / 2 - marg) / (R * forma), (Double(uscita.1) / 2 - marg) / (R / forma))
        let mw = R * forma * entra, mh = R / forma * entra
        let cx = imp.angoloLogo % 2 == 1 ? Double(uscita.0) - marg - mw : marg + mw
        let cy = imp.angoloLogo >= 2 ? Double(uscita.1) - marg - mh : marg + mh
        let u = colore ? lut : nil
        return [
            SIMD4(Float(uscita.0), Float(uscita.1), Float(sorgente.0), Float(sorgente.1)),
            SIMD4(Float(mezza), Float(spost), imp.fisheye ? 1 : 0, Float(teta)),
            SIMD4(Float(H[0].x), Float(H[0].y), Float(H[0].z), 0),
            SIMD4(Float(T), pieno ? 1 : 0, logo ? 1 : 0, 0),
            SIMD4(Float(cx), Float(cy), Float(mw), Float(mh)),
            SIMD4(Float(H[1].x), Float(H[1].y), Float(H[1].z), 0),
            SIMD4(Float(H[2].x), Float(H[2].y), Float(H[2].z), 0),
            SIMD4(u == nil ? 0 : Float(imp.lutForza), Float(u?.n ?? 2), 0, 0),
            SIMD4(u?.mn ?? SIMD3(0, 0, 0), 0),
            SIMD4(u?.mx ?? SIMD3(1, 1, 1), 0),
            colore ? SIMD4(Float(imp.luminosita * 0.5), Float(imp.contrasto), Float(imp.saturazione), 0) : SIMD4(0, 1, 1, 0),
        ]
    }

    private func texture(_ pb: CVPixelBuffer, _ piano: Int, _ f: MTLPixelFormat) -> (CVMetalTexture, MTLTexture)? {
        let w = CVPixelBufferIsPlanar(pb) ? CVPixelBufferGetWidthOfPlane(pb, piano) : CVPixelBufferGetWidth(pb)
        let h = CVPixelBufferIsPlanar(pb) ? CVPixelBufferGetHeightOfPlane(pb, piano) : CVPixelBufferGetHeight(pb)
        var cv: CVMetalTexture?
        guard let c = cache, CVMetalTextureCacheCreateTextureFromImage(nil, c, pb, nil, f, w, h, piano, &cv) == kCVReturnSuccess,
              let cvt = cv, let t = CVMetalTextureGetTexture(cvt) else { return nil }
        return (cvt, t)
    }

    private static func nuovoPool(_ w: Int, _ h: Int) -> CVPixelBufferPool? {
        let a: [String: Any] = [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: w, kCVPixelBufferHeightKey as String: h,
            kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
            kCVPixelBufferMetalCompatibilityKey as String: true,
        ]
        var p: CVPixelBufferPool?
        CVPixelBufferPoolCreate(nil, nil, a as CFDictionary, &p)
        return p
    }

    /// Esegue lo shader da `pb` a una nuova immagine BGRA.
    private func rendi(_ pb: CVPixelBuffer, _ pool: CVPixelBufferPool, _ p: [SIMD4<Float>]) -> CVPixelBuffer? {
        var out: CVPixelBuffer?
        guard CVPixelBufferPoolCreatePixelBuffer(nil, pool, &out) == kCVReturnSuccess, let o = out,
              let y = texture(pb, 0, .r8Unorm), let c = texture(pb, 1, .rg8Unorm), let to = texture(o, 0, .bgra8Unorm),
              let cb = codaGPU.makeCommandBuffer(), let e = cb.makeComputeCommandEncoder() else { return nil }
        e.setComputePipelineState(pipeline)
        e.setTexture(y.1, index: 0); e.setTexture(c.1, index: 1); e.setTexture(logo, index: 2); e.setTexture(to.1, index: 3)
        e.setTexture(lut?.t ?? lutVuota, index: 4)
        var par = p
        e.setBytes(&par, length: MemoryLayout<SIMD4<Float>>.stride * par.count, index: 0)
        let tg = MTLSize(width: 16, height: 16, depth: 1)
        e.dispatchThreadgroups(MTLSize(width: (CVPixelBufferGetWidth(o) + 15) / 16, height: (CVPixelBufferGetHeight(o) + 15) / 16, depth: 1),
                               threadsPerThreadgroup: tg)
        e.endEncoding()
        cb.commit(); cb.waitUntilCompleted()
        _ = (y.0, c.0, to.0)   // tenute vive fino a qui
        CVBufferSetAttachment(o, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, .shouldPropagate)
        CVBufferSetAttachment(o, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2, .shouldPropagate)
        CVBufferSetAttachment(o, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2, .shouldPropagate)
        return o
    }

    private func disegna(_ pb: CVPixelBuffer, _ t: Double, _ c: Moto) {
        let dim = imp.formato.dimensioni
        if pool == nil || poolDim != dim { pool = Uscita.nuovoPool(dim.0, dim.1); poolDim = dim }
        guard let pool = pool else { return }
        let (_, (mezza, spost)) = margini()
        let pieno = CVPixelBufferGetPixelFormatType(pb) == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
        let p = parametri(uscita: dim, sorgente: (CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb)),
                          mezza: mezza, spost: spost, c: c, logo: imp.logo, pieno: pieno, colore: true)
        if let o = rendi(pb, pool, p) { prodotta?(o, t) }
    }

    // MARK: stima del movimento

    /// Immagine piccola (320×240) nello stesso spazio geometrico dell'uscita, senza stabilizzazione.
    func analisi(_ pb: CVPixelBuffer, _ c: Moto = Moto(), mezza: Double = 1) -> CVPixelBuffer? {
        if poolAnalisi == nil { poolAnalisi = Uscita.nuovoPool(320, 240) }
        guard let pool = poolAnalisi else { return nil }
        let pieno = CVPixelBufferGetPixelFormatType(pb) == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
        return rendi(pb, pool, parametri(uscita: (320, 240), sorgente: (CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb)),
                                         mezza: mezza, spost: 0, c: c, logo: false, pieno: pieno))
    }

    private func misura(_ pb: CVPixelBuffer, _ sc: Moto) -> Moto {
        let t0 = adesso()
        defer { msAnalisi = msAnalisi * 0.95 + (adesso() - t0) * 1000 * 0.05 }
        guard let a = analisi(pb, sc) else { return Moto() }
        return Uscita.moto(a, stimatore, passo: 1) ?? Moto()
    }

    /// Movimento del contenuto dall'immagine precedente data allo stesso stimatore fino a questa (BGRA).
    /// `passo` 1 = tutti i pixel, 4 = uno ogni 4 (immagini grandi). Nessun risultato se non è
    /// misurabile (stacco, flip velocissimo, immagine senza dettagli).
    static func moto(_ pb: CVPixelBuffer, _ st: OpaquePointer?, passo: Int) -> Moto? {
        CVPixelBufferLockBaseAddress(pb, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pb, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(pb) else { return nil }
        var m = iml_moto()
        let riga = CVPixelBufferGetBytesPerRow(pb)
        // canale verde di BGRA come grigio
        guard iml_stab_misura(st, base.assumingMemoryBound(to: UInt8.self) + 1, Int32(riga * passo), Int32(4 * passo), &m) != 0
        else { return nil }
        let r = Moto(x: m.x * segni.x, y: m.y * segni.y, a: m.a * segni.a, s: m.s * segni.s)
        if abs(r.x) > 0.4 || abs(r.y) > 0.4 || abs(r.a) > 0.35 || abs(r.s) > 0.2 { return nil }
        return r
    }
    static var segni = Moto(x: 1, y: 1, a: 1, s: 1)

    /// Prova dei segni: sposta l'immagine di una quantità nota e guarda cosa misura lo stimatore.
    func calibra(_ pb: CVPixelBuffer) {
        coda.sync {
            for noto in [Moto(x: 0.05), Moto(y: 0.03), Moto(a: 0.03), Moto(s: 0.02), Moto(x: 0.05, y: 0.03, a: 0.03, s: 0.02)] {
                // mezza 0.8: niente bordi neri nell'immagine spostata, come nel volo vero
                guard let a = analisi(pb, mezza: 0.8), let b = analisi(pb, noto, mezza: 0.8) else { return print("calibra: niente immagini") }
                let st = iml_stab_new(320, 240)
                iml_stab_lente(st, tan(imp.campoLente / 2 * .pi / 180 * 0.6), 0.8)
                _ = Uscita.moto(a, st, passo: 1)
                let m = Uscita.moto(b, st, passo: 1)
                iml_stab_free(st)
                print(String(format: "calibra: atteso x %.3f y %.3f a %.3f s %.3f | misura x %.3f y %.3f a %.3f s %.3f",
                             -noto.x / 0.8, -noto.y / 0.8, -noto.a, -noto.s, m?.x ?? .nan, m?.y ?? .nan, m?.a ?? .nan, m?.s ?? .nan))
            }
        }
    }
}
