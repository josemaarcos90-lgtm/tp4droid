// See romzip.h. Reads the zip's central directory itself and inflates with zlib.
#include "romzip.h"

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <zlib.h>

// A ROM inside a .zip: the .sfc/.smc (or Mega Drive .md/.bin/.gen) entry (else the biggest), stored or deflated. Returns a
// new SDL_malloc'd buffer, or NULL if this isn't a zip or holds nothing usable.
void* tg_unzip_rom(const unsigned char* zip, size_t size, size_t* outSize) {
  #define RD16(p) ((unsigned) (p)[0] | (unsigned) (p)[1] << 8)
  #define RD32(p) ((uint32_t) RD16(p) | (uint32_t) RD16((p) + 2) << 16)
  if(size < 22 || RD32(zip) != 0x04034b50) return NULL;
  // The end of central directory record, within the last 64 KB + 22 bytes.
  size_t eocd = 0;
  bool found = false;
  for(size_t i = size - 22 + 1; i-- > 0 && size - i <= 65557; ) {
    if(RD32(zip + i) == 0x06054b50) { eocd = i; found = true; break; }
  }
  if(!found) return NULL;
  unsigned entries = RD16(zip + eocd + 10);
  size_t cd = RD32(zip + eocd + 16);
  long best = -1;
  bool bestIsRom = false;
  uint32_t bestComp = 0, bestRaw = 0, bestLocal = 0;
  unsigned bestMethod = 0;
  for(unsigned e = 0; e < entries; e++) {
    if(cd + 46 > size || RD32(zip + cd) != 0x02014b50) return NULL;
    unsigned method = RD16(zip + cd + 10);
    uint32_t comp = RD32(zip + cd + 20), raw = RD32(zip + cd + 24), local = RD32(zip + cd + 42);
    unsigned nameLen = RD16(zip + cd + 28), extraLen = RD16(zip + cd + 30), commentLen = RD16(zip + cd + 32);
    if(cd + 46 + nameLen > size) return NULL;
    const char* name = (const char*) zip + cd + 46;
    const char* ext = name + nameLen - 4;
    bool isRom = nameLen > 4 && (SDL_strncasecmp(ext, ".sfc", 4) == 0 || SDL_strncasecmp(ext, ".smc", 4) == 0 ||
                                 SDL_strncasecmp(ext, ".bin", 4) == 0 || SDL_strncasecmp(ext, ".gen", 4) == 0 ||
                                 SDL_strncasecmp(ext + 1, ".md", 3) == 0);
    if((method == 0 || method == 8) && raw > 0 && raw <= 8u << 20 &&
       (best < 0 || (isRom && !bestIsRom) || (isRom == bestIsRom && raw > bestRaw))) {
      best = e; bestIsRom = isRom; bestComp = comp; bestRaw = raw; bestLocal = local; bestMethod = method;
    }
    cd += 46 + nameLen + extraLen + commentLen;
  }
  if(best < 0 || (size_t) bestLocal + 30 > size || RD32(zip + bestLocal) != 0x04034b50) return NULL;
  size_t dataAt = bestLocal + 30 + RD16(zip + bestLocal + 26) + RD16(zip + bestLocal + 28);
  if(dataAt > size || bestComp > size - dataAt) return NULL;
  unsigned char* out = SDL_malloc(bestRaw);
  if(out == NULL) return NULL;
  bool ok = false;
  if(bestMethod == 0) {
    if(bestComp == bestRaw) { SDL_memcpy(out, zip + dataAt, bestRaw); ok = true; }
  } else {
    z_stream z;
    SDL_zero(z);
    if(inflateInit2(&z, -MAX_WBITS) == Z_OK) {
      z.next_in = (Bytef*) (zip + dataAt);
      z.avail_in = bestComp;
      z.next_out = out;
      z.avail_out = bestRaw;
      ok = inflate(&z, Z_FINISH) == Z_STREAM_END && z.total_out == bestRaw;
      inflateEnd(&z);
    }
  }
  if(!ok) { SDL_free(out); return NULL; }
  *outSize = bestRaw;
  return out;
  #undef RD16
  #undef RD32
}
