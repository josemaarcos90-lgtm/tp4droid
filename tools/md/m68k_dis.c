// 68000 disassembly with our own core (src/md/m68k.c), to compare against capstone
// (tools/md/m68dis.py) and to read the Mega Drive ROM.
//
//   m68k_dis <rom> <hex addr> <count>            disassemble, like m68dis.py
//   m68k_dis --sizes <rom> <hex from> <hex to>   one line per address: "addr size"
//   m68k_dis --opcodes                           every opcode word, with a fixed tail

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md/m68k.h"

#define kTail 32

static uint8_t* readFile(const char* path, size_t* size) {
  FILE* f = fopen(path, "rb");
  if(f == NULL) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t* d = malloc((size_t) n + kTail);
  if(d == NULL) { fclose(f); return NULL; }
  if(fread(d, 1, (size_t) n, f) != (size_t) n) { free(d); fclose(f); return NULL; }
  fclose(f);
  memset(d + n, 0, kTail); // room for a word read past the end
  *size = (size_t) n;
  return d;
}

// The bytes every opcode sweep puts after the opcode word, so that the extension words
// (displacements, register lists, immediates) are the same for both decoders.
static void tail(uint8_t* buf) {
  // A small low byte in the first extension word keeps the immediate operands (bit
  // numbers, the CCR masks) inside the ranges the part allows, where capstone checks them.
  static const uint8_t kTailBytes[30] = {0x00,0x12,0x34,0x56,0x78,0x9A,0xBC,0xDE,0xF0,0x00,0x12,0x34,0x56,0x78,0x9A,0xBC,0xDE,0xF0,0x00,0x12,0x34,0x56,0x78,0x9A,0xBC,0xDE,0xF0,0x00,0x12,0x34};
  for(int i = 0; i < 30; i++) buf[i + 2] = kTailBytes[i];
}

int main(int argc, char** argv) {
  if(argc == 2 && strcmp(argv[1], "--opcodes") == 0) {
    uint8_t buf[kTail];
    char text[128];
    for(int op = 0; op < 0x10000; op++) {
      buf[0] = (uint8_t) (op >> 8);
      buf[1] = (uint8_t) op;
      tail(buf);
      int len = m68k_disassemble(buf, sizeof buf, 0, text, sizeof text);
      printf("%04x %d %s\n", op, len, len ? text : "dc.w");
    }
    return 0;
  }
  if(argc == 5 && strcmp(argv[1], "--sizes") == 0) {
    size_t size;
    uint8_t* code = readFile(argv[2], &size);
    if(code == NULL) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
    uint32_t from = (uint32_t) strtoul(argv[3], NULL, 16), to = (uint32_t) strtoul(argv[4], NULL, 16);
    char text[128];
    for(uint32_t a = from; a < to && a < size; a++) {
      int len = m68k_disassemble(code, size, a, text, sizeof text);
      printf("%06x %d\n", a, len);
    }
    return 0;
  }
  if(argc == 5 && strcmp(argv[1], "--walk") == 0) {
    // The addresses a linear disassembly actually reaches, which is where a decoder has
    // to agree with another one.
    size_t size;
    uint8_t* code = readFile(argv[2], &size);
    if(code == NULL) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
    uint32_t a = (uint32_t) strtoul(argv[3], NULL, 16);
    long steps = strtol(argv[4], NULL, 10);
    char text[128];
    for(long i = 0; i < steps && a < size; i++) {
      int len = m68k_disassemble(code, size, a, text, sizeof text);
      printf("%06x %d %s\n", a, len, len ? text : "dc.w");
      a += len > 0 ? (uint32_t) len : 2u;
    }
    return 0;
  }
  if(argc == 4) {
    size_t size;
    uint8_t* code = readFile(argv[1], &size);
    if(code == NULL) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    uint32_t a = (uint32_t) strtoul(argv[2], NULL, 16);
    long count = strtol(argv[3], NULL, 10);
    char text[128];
    for(long i = 0; i < count && a < size; i++) {
      int len = m68k_disassemble(code, size, a, text, sizeof text);
      if(len == 0) {
        printf("%06x  dc.w     $%04x\n", a, (code[a] << 8) | code[a + 1]);
        a += 2;
      } else {
        printf("%06x  %-8s %s\n", a, text, "");
        a += (uint32_t) len;
      }
    }
    return 0;
  }
  fprintf(stderr, "usage: m68k_dis <rom> <hexaddr> <count>\n"
                  "       m68k_dis --sizes <rom> <hexfrom> <hexto>\n"
                  "       m68k_dis --walk <rom> <hexfrom> <steps>\n"
                  "       m68k_dis --opcodes\n");
  return 2;
}
