// Renders a song of the Mega Drive Top Gear 2's music (src/md/md_music.c) to a WAV file,
// for checking the Z80, YM2612 and PSG by ear.
//   md_music_wav <rom.md or .zip> <song 1-6> <seconds> <out.wav>

#include <stdio.h>
#include <stdlib.h>

#include "../src/md/md_music.h"

static void put32(FILE* f, uint32_t v) { for(int i = 0; i < 4; i++) fputc((v >> (8 * i)) & 0xFF, f); }
static void put16(FILE* f, uint16_t v) { fputc(v & 0xFF, f); fputc(v >> 8, f); }

int main(int argc, char** argv) {
  if(argc < 5) {
    fprintf(stderr, "usage: %s <rom.md> <song 1-6> <seconds> <out.wav>\n", argv[0]);
    return 2;
  }
  FILE* f = fopen(argv[1], "rb");
  if(f == NULL) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* rom = malloc((size_t) size);
  if(rom == NULL || fread(rom, 1, (size_t) size, f) != (size_t) size) { fprintf(stderr, "cannot read\n"); return 1; }
  fclose(f);
  MdMusic* m = md_music_create(rom, (size_t) size);
  if(m == NULL) { fprintf(stderr, "not the Mega Drive Top Gear 2\n"); return 1; }
  enum { kRate = 44100 };
  int song = atoi(argv[2]);
  int frames = (int) (atof(argv[3]) * kRate);
  int16_t* pcm = malloc((size_t) frames * 4);
  // A moment for the driver to set up, as the game gives it before the first song.
  md_music_render(m, pcm, kRate / 4, kRate);
  md_music_play(m, song);
  md_music_render(m, pcm, frames, kRate);
  FILE* out = fopen(argv[4], "wb");
  if(out == NULL) { fprintf(stderr, "cannot write %s\n", argv[4]); return 1; }
  fwrite("RIFF", 1, 4, out); put32(out, 36 + (uint32_t) frames * 4); fwrite("WAVEfmt ", 1, 8, out);
  put32(out, 16); put16(out, 1); put16(out, 2); put32(out, kRate); put32(out, kRate * 4); put16(out, 4); put16(out, 16);
  fwrite("data", 1, 4, out); put32(out, (uint32_t) frames * 4);
  fwrite(pcm, 4, (size_t) frames, out);
  fclose(out);
  long peak = 0;
  double sum = 0;
  for(int i = 0; i < frames * 2; i++) { long v = labs(pcm[i]); if(v > peak) peak = v; sum += (double) pcm[i] * pcm[i]; }
  printf("song %d: %d frames, peak %ld, rms %.0f\n", song, frames, peak, frames ? __builtin_sqrt(sum / (frames * 2)) : 0);
  md_music_free(m);
  free(pcm);
  free(rom);
  return 0;
}
