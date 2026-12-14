// Uscita Syphon (per OBS: sorgente "Syphon Client"). Usa Syphon-Framework (BSD), vedi NOTICE.
#include <CoreVideo/CoreVideo.h>
#include <stdbool.h>

typedef struct iml_syphon iml_syphon;
iml_syphon *iml_syphon_new(const char *nome);
/// Pubblica un'immagine (NV12). Se nessuno è collegato non fa niente. Non blocca.
void iml_syphon_pubblica(iml_syphon *s, CVPixelBufferRef pb);
int iml_syphon_clienti(iml_syphon *s);
