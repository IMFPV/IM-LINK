// Server Syphon senza Metal né OpenGL: converte NV12 → BGRA direttamente nell'IOSurface
// condivisa (VTPixelTransferSession, hardware), poi la annuncia ai client.
// Convenzione Syphon: riga 0 della superficie = in alto (come le texture Metal non capovolte).
#import <Syphon/SyphonServerBase.h>
#import <Syphon/SyphonSubclassing.h>
#import <VideoToolbox/VideoToolbox.h>
#include "syphon.h"

@interface IMLServer : SyphonServerBase
@end
@implementation IMLServer {
    VTPixelTransferSessionRef _vt;
    CVPixelBufferRef _dest;
    size_t _w, _h;
}
- (void)pubblica:(CVPixelBufferRef)pb {
    if (!self.hasClients) return;
    size_t w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb);
    if (!_vt && VTPixelTransferSessionCreate(NULL, &_vt) != noErr) return;
    if (!_dest || w != _w || h != _h) {
        if (_dest) { CVPixelBufferRelease(_dest); _dest = NULL; }
        IOSurfaceRef sup = [self newSurfaceForWidth:w height:h options:nil];
        if (!sup) return;
        CVPixelBufferCreateWithIOSurface(NULL, sup, NULL, &_dest);
        CFRelease(sup);
        if (!_dest) return;
        CVBufferSetAttachment(_dest, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(_dest, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
        _w = w; _h = h;
    }
    if (VTPixelTransferSessionTransferImage(_vt, pb, _dest) == noErr) [self publish];
}
- (int)clienti { return self.hasClients ? 1 : 0; }
- (void)dealloc {
    if (_dest) CVPixelBufferRelease(_dest);
    if (_vt) { VTPixelTransferSessionInvalidate(_vt); CFRelease(_vt); }
}
@end

iml_syphon *iml_syphon_new(const char *nome) {
    IMLServer *s = [[IMLServer alloc] initWithName:[NSString stringWithUTF8String:nome] options:nil];
    return (__bridge_retained iml_syphon *)s;
}
void iml_syphon_pubblica(iml_syphon *s, CVPixelBufferRef pb) {
    @autoreleasepool { [(__bridge IMLServer *)s pubblica:pb]; }
}
int iml_syphon_clienti(iml_syphon *s) { return [(__bridge IMLServer *)s clienti]; }
