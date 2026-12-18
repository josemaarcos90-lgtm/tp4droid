
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "ppu.h"
#include "snes.h"
#include "statehandler.h"

// array for layer definitions per mode:
//   0-7: mode 0-7; 8: mode 1 + l3prio; 9: mode 7 + extbg

//   0-3; layers 1-4; 4: sprites; 5: nonexistent
static const int layersPerMode[10][12] = {
  {4, 0, 1, 4, 0, 1, 4, 2, 3, 4, 2, 3},
  {4, 0, 1, 4, 0, 1, 4, 2, 4, 2, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5},
  {4, 0, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5},
  {4, 4, 4, 0, 4, 5, 5, 5, 5, 5, 5, 5},
  {2, 4, 0, 1, 4, 0, 1, 4, 4, 2, 5, 5},
  {4, 4, 1, 4, 0, 4, 1, 5, 5, 5, 5, 5}
};

static const int prioritysPerMode[10][12] = {
  {3, 1, 1, 2, 0, 0, 1, 1, 1, 0, 0, 0},
  {3, 1, 1, 2, 0, 0, 1, 1, 0, 0, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5},
  {3, 1, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5},
  {3, 2, 1, 0, 0, 5, 5, 5, 5, 5, 5, 5},
  {1, 3, 1, 1, 2, 0, 0, 1, 0, 0, 5, 5},
  {3, 2, 1, 1, 0, 0, 0, 5, 5, 5, 5, 5}
};

static const int layerCountPerMode[10] = {
  12, 10, 8, 8, 8, 8, 6, 5, 10, 7
};

static const int bitDepthsPerMode[10][4] = {
  {2, 2, 2, 2},
  {4, 4, 2, 5},
  {4, 4, 5, 5},
  {8, 4, 5, 5},
  {8, 2, 5, 5},
  {4, 2, 5, 5},
  {4, 5, 5, 5},
  {8, 5, 5, 5},
  {4, 4, 2, 5},
  {8, 7, 5, 5}
};

static const int spriteSizes[8][2] = {
  {8, 16}, {8, 32}, {8, 64}, {16, 32},
  {16, 64}, {32, 64}, {16, 32}, {16, 32}
};

static void ppu_handlePixel(Ppu* ppu, int x, int y);
static bool ppu_fastLine(Ppu* ppu, int y);
static void ppu_initPlaneSpread(void);
static void ppu_fillWindowStates(Ppu* ppu, int layer);
static int ppu_getPixel(Ppu* ppu, int x, int y, bool sub, int* r, int* g, int* b);
static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row);
static int ppu_getPixelForBgLayer(Ppu* ppu, int x, int y, int layer, bool priority);
static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly);
static void ppu_calculateMode7Starts(Ppu* ppu, int y);
static int ppu_getPixelForMode7(Ppu* ppu, int x, int layer, bool priority);
static bool ppu_getWindowState(Ppu* ppu, int layer, int x);
static void ppu_evaluateSprites(Ppu* ppu, int line);
static uint16_t ppu_getVramRemap(Ppu* ppu);

Ppu* ppu_init(Snes* snes) {
  Ppu* ppu = calloc(1, sizeof(Ppu));  // zeroed: fields added later rely on it
  ppu->snes = snes;
  ppu_initPlaneSpread();
  ppu->lineCaching = false;
  ppu->objGrounds = NULL;
  ppu->objFlags = NULL;
  ppu->winWide = NULL;
  ppu->winKey = NULL;
  memset(ppu->objFlag, 0, sizeof(ppu->objFlag));
  ppu->raceFrame = NULL;
  ppu->full = NULL;
  ppu->fullComposing = false;
  ppu->fullSkipDraw = false;
  ppu->fullArmed = 0;
  ppu->fullShown = 0;
  ppu->roadScale = 0;
  ppu->hudMapTop = ppu->hudSpeedBottom = ppu->hudStay = ppu->viewLow = false;
  ppu->objIdents = NULL;
  ppu->objExtra = NULL;
  ppu->objAnchorXs = NULL;
  ppu->objAnchorYs = NULL;
  ppu->lineDepths = NULL;
  ppu->lineCams = NULL;
  ppu->interp = false;
  ppu->twoViews = NULL;
  memset(ppu->objIdent, 0, sizeof(ppu->objIdent));
  memset(ppu->objAnchorX, 0, sizeof(ppu->objAnchorX));
  memset(ppu->objAnchorY, 0, sizeof(ppu->objAnchorY));
  ppu->lineDepth = PPU_NO_DEPTH;
  ppu->lineCam = 0;
  ppu->wideMargin = 0;
  ppu->wideBuffer = NULL;
  ppu->insetBuffer = NULL;
  ppu->soloInset = ppu->insetShown = false;
  ppu->lineLeft = 0;
  ppu->lineRight = 256;
  ppu->hudMargin = 0;
  ppu->hudLine = NULL;
  ppu->camSmooth = ppu->objGroundOrder = false;
  ppu->tallRow = ppu->tallAnchor = 0;
  ppu->lineOut = NULL;
  for(int i = 0; i < PPU_OBJS; i++) ppu->objGround[i] = PPU_NO_GROUND;
  memset(ppu->objShift, 0, sizeof(ppu->objShift));
  memset(ppu->objAlpha, 0, sizeof(ppu->objAlpha));
  ppu_setPixelOutputFormat(ppu, ppu_pixelOutputFormatBGRX);
  return ppu;
}

void ppu_free(Ppu* ppu) {
  free(ppu->full);
  free(ppu->wideBuffer);
  free(ppu->insetBuffer);
  free(ppu);
}

void ppu_reset(Ppu* ppu) {
  memset(ppu->vram, 0, sizeof(ppu->vram));
  ppu->vramPointer = 0;
  ppu->vramIncrementOnHigh = false;
  ppu->vramIncrement = 1;
  ppu->vramRemapMode = 0;
  ppu->vramReadBuffer = 0;
  memset(ppu->cgram, 0, sizeof(ppu->cgram));
  ppu->cgramPointer = 0;
  ppu->cgramSecondWrite = false;
  ppu->cgramBuffer = 0;
  memset(ppu->oam, 0, sizeof(ppu->oam));
  memset(ppu->highOam, 0, sizeof(ppu->highOam));
  ppu->objExtras = 0;
  ppu->oamAdr = 0;
  ppu->oamAdrWritten = 0;
  ppu->oamInHigh = false;
  ppu->oamInHighWritten = false;
  ppu->oamSecondWrite = false;
  ppu->oamBuffer = 0;
  ppu->objPriority = false;
  ppu->objTileAdr1 = 0;
  ppu->objTileAdr2 = 0;
  ppu->objSize = 0;
  memset(ppu->objPixelBuffer, 0, sizeof(ppu->objPixelBuffer));
  memset(ppu->objPriorityBuffer, 0, sizeof(ppu->objPriorityBuffer));
  ppu->timeOver = false;
  ppu->rangeOver = false;
  ppu->objInterlace = false;
  for(int i = 0; i < 4; i++) {
    ppu->bgLayer[i].hScroll = 0;
    ppu->bgLayer[i].vScroll = 0;
    ppu->bgLayer[i].tilemapWider = false;
    ppu->bgLayer[i].tilemapHigher = false;
    ppu->bgLayer[i].tilemapAdr = 0;
    ppu->bgLayer[i].tileAdr = 0;
    ppu->bgLayer[i].bigTiles = false;
    ppu->bgLayer[i].mosaicEnabled = false;
  }
  ppu->scrollPrev = 0;
  ppu->scrollPrev2 = 0;
  ppu->mosaicSize = 1;
  ppu->mosaicStartLine = 1;
  for(int i = 0; i < 5; i++) {
    ppu->layer[i].mainScreenEnabled = false;
    ppu->layer[i].subScreenEnabled = false;
    ppu->layer[i].mainScreenWindowed = false;
    ppu->layer[i].subScreenWindowed = false;
  }
  memset(ppu->m7matrix, 0, sizeof(ppu->m7matrix));
  ppu->m7prev = 0;
  ppu->m7largeField = false;
  ppu->m7charFill = false;
  ppu->m7xFlip = false;
  ppu->m7yFlip = false;
  ppu->m7extBg = false;
  ppu->m7startX = 0;
  ppu->m7startY = 0;
  for(int i = 0; i < 6; i++) {
    ppu->windowLayer[i].window1enabled = false;
    ppu->windowLayer[i].window2enabled = false;
    ppu->windowLayer[i].window1inversed = false;
    ppu->windowLayer[i].window2inversed = false;
    ppu->windowLayer[i].maskLogic = 0;
  }
  ppu->window1left = 0;
  ppu->window1right = 0;
  ppu->window2left = 0;
  ppu->window2right = 0;
  ppu->window1leftW = ppu->window2leftW = -0x8000;
  ppu->window1rightW = ppu->window2rightW = 0;
  ppu->clipMode = 0;
  ppu->preventMathMode = 0;
  ppu->addSubscreen = false;
  ppu->subtractColor = false;
  ppu->halfColor = false;
  memset(ppu->mathEnabled, 0, sizeof(ppu->mathEnabled));
  ppu->fixedColorR = 0;
  ppu->fixedColorG = 0;
  ppu->fixedColorB = 0;
  ppu->forcedBlank = true;
  ppu->brightness = 0;
  ppu->mode = 0;
  ppu->bg3priority = false;
  ppu->evenFrame = false;
  ppu->pseudoHires = false;
  ppu->overscan = false;
  ppu->frameOverscan = false;
  ppu->interlace = false;
  ppu->frameInterlace = false;
  ppu->directColor = false;
  ppu->hCount = 0;
  ppu->vCount = 0;
  ppu->hCountSecond = false;
  ppu->vCountSecond = false;
  ppu->countersLatched = false;
  ppu->ppu1openBus = 0;
  ppu->ppu2openBus = 0;
  memset(ppu->pixelBuffer, 0, sizeof(ppu->pixelBuffer));
}

void ppu_handleState(Ppu* ppu, StateHandler* sh) {
  sh_handleBools(sh,
    &ppu->vramIncrementOnHigh, &ppu->cgramSecondWrite, &ppu->oamInHigh, &ppu->oamInHighWritten, &ppu->oamSecondWrite,
    &ppu->objPriority, &ppu->timeOver, &ppu->rangeOver, &ppu->objInterlace, &ppu->m7largeField, &ppu->m7charFill,
    &ppu->m7xFlip, &ppu->m7yFlip, &ppu->m7extBg, &ppu->addSubscreen, &ppu->subtractColor, &ppu->halfColor,
    &ppu->mathEnabled[0], &ppu->mathEnabled[1], &ppu->mathEnabled[2], &ppu->mathEnabled[3], &ppu->mathEnabled[4],
    &ppu->mathEnabled[5], &ppu->forcedBlank, &ppu->bg3priority, &ppu->evenFrame, &ppu->pseudoHires, &ppu->overscan,
    &ppu->frameOverscan, &ppu->interlace, &ppu->frameInterlace, &ppu->directColor, &ppu->hCountSecond, &ppu->vCountSecond,
    &ppu->countersLatched, NULL
  );
  sh_handleBytes(sh,
    &ppu->vramRemapMode, &ppu->cgramPointer, &ppu->cgramBuffer, &ppu->oamAdr, &ppu->oamAdrWritten, &ppu->oamBuffer,
    &ppu->objSize, &ppu->scrollPrev, &ppu->scrollPrev2, &ppu->mosaicSize, &ppu->mosaicStartLine, &ppu->m7prev,
    &ppu->window1left, &ppu->window1right, &ppu->window2left, &ppu->window2right, &ppu->clipMode, &ppu->preventMathMode,
    &ppu->fixedColorR, &ppu->fixedColorG, &ppu->fixedColorB, &ppu->brightness, &ppu->mode,
    &ppu->ppu1openBus, &ppu->ppu2openBus, NULL
  );
  sh_handleWords(sh,
    &ppu->vramPointer, &ppu->vramIncrement, &ppu->vramReadBuffer, &ppu->objTileAdr1, &ppu->objTileAdr2,
    &ppu->hCount, &ppu->vCount, NULL
  );
  sh_handleWordsS(sh,
    &ppu->m7matrix[0], &ppu->m7matrix[1], &ppu->m7matrix[2], &ppu->m7matrix[3], &ppu->m7matrix[4], &ppu->m7matrix[5],
    &ppu->m7matrix[6], &ppu->m7matrix[7], NULL
  );
  sh_handleIntsS(sh, &ppu->m7startX, &ppu->m7startY, NULL);
  for(int i = 0; i < 4; i++) {
    sh_handleBools(sh,
      &ppu->bgLayer[i].tilemapWider, &ppu->bgLayer[i].tilemapHigher, &ppu->bgLayer[i].bigTiles,
      &ppu->bgLayer[i].mosaicEnabled, NULL
    );
    sh_handleWords(sh,
      &ppu->bgLayer[i].hScroll, &ppu->bgLayer[i].vScroll, &ppu->bgLayer[i].tilemapAdr, &ppu->bgLayer[i].tileAdr, NULL
    );
  }
  for(int i = 0; i < 5; i++) {
    sh_handleBools(sh,
      &ppu->layer[i].mainScreenEnabled, &ppu->layer[i].subScreenEnabled, &ppu->layer[i].mainScreenWindowed,
      &ppu->layer[i].subScreenWindowed, NULL
    );
  }
  for(int i = 0; i < 6; i++) {
    sh_handleBools(sh,
      &ppu->windowLayer[i].window1enabled, &ppu->windowLayer[i].window1inversed, &ppu->windowLayer[i].window2enabled,
      &ppu->windowLayer[i].window2inversed, NULL
    );
    sh_handleBytes(sh, &ppu->windowLayer[i].maskLogic, NULL);
  }
  sh_handleWordArray(sh, ppu->vram, 0x8000);
  sh_handleWordArray(sh, ppu->cgram, 0x100);
  sh_handleWordArray(sh, ppu->oam, 0x100);
  sh_handleByteArray(sh, ppu->highOam, 0x20);
  sh_handleByteArray(sh, ppu->objPixelBuffer + PPU_OBJX(0), 256);
  sh_handleByteArray(sh, ppu->objPriorityBuffer + PPU_OBJX(0), 256);
}

bool ppu_checkOverscan(Ppu* ppu) {
  // called at (0,225)
  ppu->frameOverscan = ppu->overscan; // set if we have a overscan-frame
  return ppu->frameOverscan;
}

void ppu_handleVblank(Ppu* ppu) {
  // called either right after ppu_checkOverscan at (0,225), or at (0,240)
  if(ppu->raceFrame) ppu_fullCompose(ppu);
  if(!ppu->forcedBlank) {
    ppu->oamAdr = ppu->oamAdrWritten;
    ppu->oamInHigh = ppu->oamInHighWritten;
    ppu->oamSecondWrite = false;
  }
  ppu->frameInterlace = ppu->interlace; // set if we have a interlaced frame
}

void ppu_handleFrameStart(Ppu* ppu) {
  // called at (0, 0)
  ppu->mosaicStartLine = 1;
  ppu->rangeOver = false;
  ppu->timeOver = false;
  ppu->evenFrame = !ppu->evenFrame;
}

void ppu_runLine(Ppu* ppu, int line) {
  // called for lines 1-224/239
  // evaluate sprites
  memset(ppu->objPixelBuffer, 0, sizeof(ppu->objPixelBuffer));
  if(ppu->objFlags) memset(ppu->objAlpha, 0, sizeof(ppu->objAlpha));
  if(!ppu->forcedBlank) ppu_evaluateSprites(ppu, line - 1);
  // actual line
  if(ppu->mode == 7) ppu_calculateMode7Starts(ppu, line);
  // Top Gear port: a race frame that will be redrawn at vblank needn't be drawn now.
  if(!(ppu->fullArmed && ppu->fullSkipDraw && !ppu->fullComposing)) {
    ppu->lineCaching = true;
    ppu->winValid = 0;
    ppu->bgRowReady = 0;
    for(int i = 0; i < 4; i++) ppu->tileRow[i].valid = false;
    if(!ppu_fastLine(ppu, line)) {
      for(int x = ppu->lineLeft; x < ppu->lineRight; x++) {
        ppu_handlePixel(ppu, x, line);
      }
    }
    ppu->lineCaching = false;
  }
  if(ppu->fullArmed && !ppu->fullComposing) ppu_fullCapture(ppu, line);
}

void ppu_setPixelOutputFormat(Ppu* ppu, int pixelOutputFormat) {
  ppu->pixelOutputFormat = pixelOutputFormat;
}

static void ppu_handlePixel(Ppu* ppu, int x, int y) {
  int r = 0, r2 = 0;
  int g = 0, g2 = 0;
  int b = 0, b2 = 0;
  if(!ppu->forcedBlank) {
    int mainLayer = ppu_getPixel(ppu, x, y, false, &r, &g, &b);
    if(ppu->objFlags && (mainLayer == 4 || mainLayer == 6) && ppu->objAlpha[PPU_OBJX(x)] > 0) {
      // a see-through (ghost) object's pixel, over what is behind it
      int ox = PPU_OBJX(x);
      float a = ppu->objAlpha[ox];
      int br = 0, bg = 0, bb = 0;
      if(a < 1) {
        uint8_t keep = ppu->objPixelBuffer[ox];
        ppu->objPixelBuffer[ox] = 0;
        ppu_getPixel(ppu, x, y, false, &br, &bg, &bb);
        ppu->objPixelBuffer[ox] = keep;
      }
      r = (int) (ppu->objR[ox] * a + br * (1 - a) + 0.5f);
      g = (int) (ppu->objG[ox] * a + bg * (1 - a) + 0.5f);
      b = (int) (ppu->objB[ox] * a + bb * (1 - a) + 0.5f);
    }
    bool colorWindowState = ppu_getWindowState(ppu, 5, x);
    if(
      ppu->clipMode == 3 ||
      (ppu->clipMode == 2 && colorWindowState) ||
      (ppu->clipMode == 1 && !colorWindowState)
    ) {
      r = 0;
      g = 0;
      b = 0;
    }
    int secondLayer = 5; // backdrop
    bool mathEnabled = mainLayer < 6 && ppu->mathEnabled[mainLayer] && !(
      ppu->preventMathMode == 3 ||
      (ppu->preventMathMode == 2 && colorWindowState) ||
      (ppu->preventMathMode == 1 && !colorWindowState)
    );
    if((mathEnabled && ppu->addSubscreen) || ppu->pseudoHires || ppu->mode == 5 || ppu->mode == 6) {
      secondLayer = ppu_getPixel(ppu, x, y, true, &r2, &g2, &b2);
    }
    // TODO: subscreen pixels can be clipped to black as well
    // TODO: math for subscreen pixels (add/sub sub to main)
    if(mathEnabled) {
      if(ppu->subtractColor) {
        r -= (ppu->addSubscreen && secondLayer != 5) ? r2 : ppu->fixedColorR;
        g -= (ppu->addSubscreen && secondLayer != 5) ? g2 : ppu->fixedColorG;
        b -= (ppu->addSubscreen && secondLayer != 5) ? b2 : ppu->fixedColorB;
      } else {
        r += (ppu->addSubscreen && secondLayer != 5) ? r2 : ppu->fixedColorR;
        g += (ppu->addSubscreen && secondLayer != 5) ? g2 : ppu->fixedColorG;
        b += (ppu->addSubscreen && secondLayer != 5) ? b2 : ppu->fixedColorB;
      }
      if(ppu->halfColor && (secondLayer != 5 || !ppu->addSubscreen)) {
        r >>= 1;
        g >>= 1;
        b >>= 1;
      }
      if(r > 31) r = 31;
      if(g > 31) g = 31;
      if(b > 31) b = 31;
      if(r < 0) r = 0;
      if(g < 0) g = 0;
      if(b < 0) b = 0;
    }
    if(!(ppu->pseudoHires || ppu->mode == 5 || ppu->mode == 6)) {
      r2 = r; g2 = g; b2 = b;
    }
  }
  if(ppu->lineOut) {
    ppu->lineOut[x - ppu->lineLeft] = (uint32_t) (((r << 3) | (r >> 2)) * ppu->brightness / 15) << 16 |
      (uint32_t) (((g << 3) | (g >> 2)) * ppu->brightness / 15) << 8 | (uint32_t) (((b << 3) | (b >> 2)) * ppu->brightness / 15);
    return;
  }
  int row = (y - 1) + (ppu->evenFrame ? 0 : 239);
  ppu->pixelBuffer[row * 2048 + x * 8 + 0 + ppu->pixelOutputFormat] = ((b2 << 3) | (b2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 1 + ppu->pixelOutputFormat] = ((g2 << 3) | (g2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 2 + ppu->pixelOutputFormat] = ((r2 << 3) | (r2 >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 4 + ppu->pixelOutputFormat] = ((b << 3) | (b >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 5 + ppu->pixelOutputFormat] = ((g << 3) | (g >> 2)) * ppu->brightness / 15;
  ppu->pixelBuffer[row * 2048 + x * 8 + 6 + ppu->pixelOutputFormat] = ((r << 3) | (r >> 2)) * ppu->brightness / 15;
}

// A plain BG layer's line (modes 0, 1 and 3, no mosaic), as ppu_getPixelForBgLayer would
// give it pixel by pixel for both priorities, a tile row (8 pixels) at a time.
// A bitplane byte spread to 8 bytes, one bit each, leftmost pixel first (and mirrored).
static uint64_t planeSpread[2][256];

static void ppu_initPlaneSpread(void) {
  if(planeSpread[0][1]) return;
  for(int v = 0; v < 256; v++) {
    uint64_t a = 0, b = 0;
    for(int xx = 0; xx < 8; xx++) {
      a |= (uint64_t) ((v >> (7 - xx)) & 1) << (8 * xx);
      b |= (uint64_t) ((v >> xx) & 1) << (8 * xx);
    }
    planeSpread[0][v] = a;
    planeSpread[1][v] = b;
  }
}

static void ppu_bgRowFill(Ppu* ppu, int layer, int y) {
  uint16_t* lo = ppu->bgRow[layer][0];
  uint16_t* hi = ppu->bgRow[layer][1];
  const BgLayer* bg = &ppu->bgLayer[layer];
  int ly = (y + bg->vScroll) & 0x3ff;
  // As ppu_getPixelForBgLayer works out, once per tile row.
  bool bigTiles = bg->bigTiles;  // modes 0, 1 and 3 only: no wide tiles but big ones
  int tileBitsX = bigTiles ? 4 : 3, tileHighBitX = bigTiles ? 0x200 : 0x100;
  int tileBitsY = bigTiles ? 4 : 3, tileHighBitY = bigTiles ? 0x200 : 0x100;
  int bitDepth = bitDepthsPerMode[ppu->mode][layer];
  int planeCount = bitDepth / 2;
  int paletteSize = bitDepth > 4 ? 256 : bitDepth > 2 ? 16 : 4;
  uint16_t rowAdr = (uint16_t) (bg->tilemapAdr + (((ly >> tileBitsY) & 0x1f) << 5));
  if((ly & tileHighBitY) && bg->tilemapHigher) rowAdr += bg->tilemapWider ? 0x800 : 0x400;
  // Top Gear port: on a wide line, a row whose original 256 pixels are all one tile (Top
  // Gear 3000's flat ground under the hills on a downhill: one row of the hills' map, all
  // grass where the game scrolls it, with other tiles just past the right edge) carries
  // that tile on into the margins.
  int uniform = -1;
  if(ppu->lineLeft < 0 || ppu->lineRight > 256) {
    for(int x = 0; x < 256; x = x == 248 ? 255 : x + 8) {
      int lx = (x + bg->hScroll) & 0x3ff;
      uint16_t a = (uint16_t) (rowAdr + ((lx >> tileBitsX) & 0x1f));
      if((lx & tileHighBitX) && bg->tilemapWider) a += 0x400;
      int t = ppu->vram[a & 0x7fff];
      if(x == 0) uniform = t;
      else if(t != uniform) { uniform = -1; break; }
    }
  }
  uint64_t anyLo = 0, anyHi = 0;
  for(int x = ppu->lineLeft; x < ppu->lineRight; ) {
    int lx = (x + bg->hScroll) & 0x3ff;
    int start = lx & 7;
    int n = 8 - start;
    if(n > ppu->lineRight - x) n = ppu->lineRight - x;
    // A tile straddling an edge of the original picture is split there.
    if(uniform >= 0 && x < 0 && x + n > 0) n = -x;
    if(uniform >= 0 && x < 256 && x + n > 256) n = 256 - x;
    uint16_t tilemapAdr = (uint16_t) (rowAdr + ((lx >> tileBitsX) & 0x1f));
    if((lx & tileHighBitX) && bg->tilemapWider) tilemapAdr += 0x400;
    uint16_t tile = ppu->vram[tilemapAdr & 0x7fff];
    if(uniform >= 0 && (x < 0 || x >= 256)) tile = (uint16_t) uniform;
    int paletteNum = (tile & 0x1c00) >> 10;
    int row = (tile & 0x8000) ? 7 - (ly & 0x7) : (ly & 0x7);
    int tileNum = tile & 0x3ff;
    if(bigTiles && (((bool) (lx & 8)) ^ ((bool) (tile & 0x4000)))) tileNum += 1;
    if(bigTiles && (((bool) (ly & 8)) ^ ((bool) (tile & 0x8000)))) tileNum += 0x10;
    if(ppu->mode == 0) paletteNum += 8 * layer;
    int base = bg->tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + row;
    uint32_t planes[4] = {ppu->vram[base & 0x7fff], 0, 0, 0};
    if(bitDepth > 2) planes[1] = ppu->vram[(base + 8) & 0x7fff];
    if(bitDepth > 4) { planes[2] = ppu->vram[(base + 16) & 0x7fff]; planes[3] = ppu->vram[(base + 24) & 0x7fff]; }
    uint16_t* dst = (tile & 0x2000) ? hi : lo;
    uint16_t* other = (tile & 0x2000) ? lo : hi;
    const uint64_t* spread = planeSpread[(tile & 0x4000) ? 1 : 0];
    int offset = paletteSize * paletteNum;
    // The 8 pixels' colour numbers, a byte each, leftmost first.
    uint64_t bits = 0;
    for(int k = 0; k < planeCount; k++) {
      bits |= spread[planes[k] & 0xff] << (2 * k);
      bits |= spread[(planes[k] >> 8) & 0xff] << (2 * k + 1);
    }
    uint64_t shown = n == 8 ? bits : (bits >> (8 * start)) & ((1ull << (8 * n)) - 1);
    if(tile & 0x2000) anyHi |= shown; else anyLo |= shown;
    for(int i = 0; i < n; i++) {
      int pixel = (int) ((bits >> (8 * (start + i))) & 0xff);
      int ox = PPU_OBJX(x + i);
      dst[ox] = (uint16_t) (pixel == 0 ? 0 : offset + pixel);
      other[ox] = 0;
    }
    x += n;
  }
  ppu->bgRowAny[layer][0] = anyLo != 0;
  ppu->bgRowAny[layer][1] = anyHi != 0;
  ppu->bgRowReady |= (uint8_t) (1 << layer);
}

static int ppu_getPixel(Ppu* ppu, int x, int y, bool sub, int* r, int* g, int* b) {
  // figure out which color is on this location on main- or subscreen, sets it in r, g, b
  // returns which layer it is: 0-3 for bg layer, 4 or 6 for sprites (depending on palette), 5 for backdrop
  int actMode = ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode;
  actMode = ppu->mode == 7 && ppu->m7extBg ? 9 : actMode;
  int layer = 5;
  int pixel = 0;
  for(int i = 0; i < layerCountPerMode[actMode]; i++) {
    int curLayer = layersPerMode[actMode][i];
    int curPriority = prioritysPerMode[actMode][i];
    bool layerActive = false;
    if(curLayer == ppu->hudLayer && ppu->hudLine) {
      // Top Gear port: the HUD's pixels bring what the windows did where they came from.
      layerActive = sub ? ppu->layer[curLayer].subScreenEnabled : ppu->layer[curLayer].mainScreenEnabled;
    } else if(!sub) {
      layerActive = ppu->layer[curLayer].mainScreenEnabled && (
        !ppu->layer[curLayer].mainScreenWindowed || !ppu_getWindowState(ppu, curLayer, x)
      );
    } else {
      layerActive = ppu->layer[curLayer].subScreenEnabled && (
        !ppu->layer[curLayer].subScreenWindowed || !ppu_getWindowState(ppu, curLayer, x)
      );
    }
    if(layerActive) {
      if(curLayer < 4) {
        // bg layer
        int lx = x;
        int ly = y;
        if(curLayer == ppu->hudLayer && ppu->hudLine) {
          // Top Gear port: the HUD's parts moved (widescreen, full view)
          int32_t s = ppu->hudLine[PPU_OBJX(x)];
          if(s < 0 || (s & (sub ? PPU_HUD_SUB_HIDDEN : PPU_HUD_MAIN_HIDDEN))) continue;
          int c = s & 0x1ff, r = (s >> 9) & 0xff;
          pixel = ppu_getPixelForBgLayer(ppu, (c + ppu->hudRowH[r]) & 0x3ff, (r + 1 + ppu->hudRowV[r]) & 0x3ff, curLayer, curPriority);
          if(pixel > 0) { layer = curLayer; break; }
          continue;
        }
        if(ppu->lineCaching && (ppu->mode == 0 || ppu->mode == 1 || ppu->mode == 3) &&
           !(ppu->bgLayer[curLayer].mosaicEnabled && ppu->mosaicSize > 1)) {
          // The layer's whole line, read once (see ppu_bgRowFill).
          if(!(ppu->bgRowReady & (1 << curLayer))) ppu_bgRowFill(ppu, curLayer, y);
          pixel = ppu->bgRow[curLayer][curPriority ? 1 : 0][PPU_OBJX(x)];
          if(pixel > 0) { layer = curLayer; break; }
          continue;
        }
        if(ppu->bgLayer[curLayer].mosaicEnabled && ppu->mosaicSize > 1) {
          lx -= lx % ppu->mosaicSize;
          ly -= (ly - ppu->mosaicStartLine) % ppu->mosaicSize;
        }
        if(ppu->mode == 7) {
          pixel = ppu_getPixelForMode7(ppu, lx, curLayer, curPriority);
        } else {
          lx += ppu->bgLayer[curLayer].hScroll;
          if(ppu->mode == 5 || ppu->mode == 6) {
            lx *= 2;
            lx += (sub || ppu->bgLayer[curLayer].mosaicEnabled) ? 0 : 1;
            if(ppu->interlace) {
              ly *= 2;
              ly += (ppu->evenFrame || ppu->bgLayer[curLayer].mosaicEnabled) ? 0 : 1;
            }
          }
          ly += ppu->bgLayer[curLayer].vScroll;
          if(ppu->mode == 2 || ppu->mode == 4 || ppu->mode == 6) {
            ppu_handleOPT(ppu, curLayer, &lx, &ly);
          }
          pixel = ppu_getPixelForBgLayer(
            ppu, lx & 0x3ff, ly & 0x3ff,
            curLayer, curPriority
          );
        }
      } else {
        // get a pixel from the sprite buffer
        pixel = 0;
        if(ppu->objPriorityBuffer[PPU_OBJX(x)] == curPriority) pixel = ppu->objPixelBuffer[PPU_OBJX(x)];
      }
    }
    if(pixel > 0) {
      layer = curLayer;
      break;
    }
  }
  if(ppu->directColor && layer < 4 && bitDepthsPerMode[actMode][layer] == 8) {
    *r = ((pixel & 0x7) << 2) | ((pixel & 0x100) >> 7);
    *g = ((pixel & 0x38) >> 1) | ((pixel & 0x200) >> 8);
    *b = ((pixel & 0xc0) >> 3) | ((pixel & 0x400) >> 8);
  } else {
    uint16_t color = ppu->cgram[pixel & 0xff];
    *r = color & 0x1f;
    *g = (color >> 5) & 0x1f;
    *b = (color >> 10) & 0x1f;
  }
  if(layer == 4 && pixel < 0xc0) layer = 6; // sprites with palette color < 0xc0
  return layer;
}

// A whole line as ppu_handlePixel draws it pixel by pixel, with what doesn't change along
// the line worked out once: the layers each screen shows in priority order, the colour
// math, and the brightness (a table in place of three divisions a pixel). For the common
// case only (modes 0, 1 and 3 without mosaic, hi-res or direct colour); false (nothing
// drawn) for the rest. Pixels of see-through objects still go through ppu_handlePixel.
typedef struct FastEntry { uint8_t layer, priority, windowed, hud, sub; } FastEntry;

static int ppu_fastScreen(Ppu* ppu, int actMode, bool sub, FastEntry* out) {
  int n = 0;
  for(int i = 0; i < layerCountPerMode[actMode]; i++) {
    int l = layersPerMode[actMode][i];
    bool on = sub ? ppu->layer[l].subScreenEnabled : ppu->layer[l].mainScreenEnabled;
    if(!on) continue;
    bool win = sub ? ppu->layer[l].subScreenWindowed : ppu->layer[l].mainScreenWindowed;
    out[n].layer = (uint8_t) l;
    out[n].priority = (uint8_t) prioritysPerMode[actMode][i];
    out[n].windowed = win;
    out[n].hud = l < 4 && l == ppu->hudLayer && ppu->hudLine != NULL;
    out[n].sub = sub;
    n++;
  }
  return n;
}

// A screen's line: for each x the first layer with a pixel there (5, the backdrop, if none)
// and its colour index. Layer by layer in priority order, each filling the pixels still
// empty, the same as going down the layers at each pixel.
static void ppu_fastScreenLine(Ppu* ppu, const FastEntry* e, int n, int y, uint8_t* layerOut, uint16_t* pixOut) {
  int left = ppu->lineLeft, right = ppu->lineRight;
  int a = PPU_OBJX(left), z = PPU_OBJX(right);
  memset(layerOut + a, 5, (size_t) (z - a));
  memset(pixOut + a, 0, (size_t) (z - a) * sizeof(uint16_t));
  int empty = z - a;
  for(int i = 0; i < n && empty > 0; i++) {
    int l = e[i].layer;
    const uint8_t* win = NULL;
    if(e[i].windowed) {
      if(!(ppu->winValid & (1 << l))) ppu_fillWindowStates(ppu, l);
      win = ppu->winState[l];
    }
    if(l < 4 && e[i].hud) {
      for(int ox = a; ox < z; ox++) {
        if(layerOut[ox] != 5) continue;
        int32_t s = ppu->hudLine[ox];
        if(s < 0 || (s & (e[i].sub ? PPU_HUD_SUB_HIDDEN : PPU_HUD_MAIN_HIDDEN))) continue;
        int c = s & 0x1ff, r = (s >> 9) & 0xff;
        int p = ppu_getPixelForBgLayer(ppu, (c + ppu->hudRowH[r]) & 0x3ff, (r + 1 + ppu->hudRowV[r]) & 0x3ff, l, e[i].priority);
        if(p > 0) { layerOut[ox] = (uint8_t) l; pixOut[ox] = (uint16_t) p; empty--; }
      }
    } else if(l < 4) {
      if(!(ppu->bgRowReady & (1 << l))) ppu_bgRowFill(ppu, l, y);
      if(!ppu->bgRowAny[l][e[i].priority ? 1 : 0]) continue;
      const uint16_t* src = ppu->bgRow[l][e[i].priority ? 1 : 0];
      for(int ox = a; ox < z; ox++) {
        uint16_t p = src[ox];
        if(p == 0 || layerOut[ox] != 5 || (win && win[ox])) continue;
        layerOut[ox] = (uint8_t) l; pixOut[ox] = p; empty--;
      }
    } else {
      uint8_t pr = e[i].priority;
      if(!(ppu->objPriorities & (1 << pr))) continue;
      for(int ox = a; ox < z; ox++) {
        uint8_t p = ppu->objPixelBuffer[ox];
        if(p == 0 || ppu->objPriorityBuffer[ox] != pr || layerOut[ox] != 5 || (win && win[ox])) continue;
        layerOut[ox] = (uint8_t) l; pixOut[ox] = p; empty--;
      }
    }
  }
}

static bool ppu_fastLine(Ppu* ppu, int y) {
  if(ppu->forcedBlank || ppu->pseudoHires) return false;
  if(ppu->mode != 0 && ppu->mode != 1 && ppu->mode != 3) return false;
  if(ppu->mode == 3 && ppu->directColor) return false;
  if(ppu->mosaicSize > 1) {
    for(int l = 0; l < 4; l++) if(ppu->bgLayer[l].mosaicEnabled) return false;
  }
  int actMode = ppu->mode == 1 && ppu->bg3priority ? 8 : ppu->mode;
  ppu->objPriorities = 0;
  for(int ox = PPU_OBJX(ppu->lineLeft); ox < PPU_OBJX(ppu->lineRight); ox++) {
    if(ppu->objPixelBuffer[ox]) ppu->objPriorities |= (uint8_t) (1 << (ppu->objPriorityBuffer[ox] & 7));
  }
  FastEntry mainE[12], subE[12];
  int mainN = ppu_fastScreen(ppu, actMode, false, mainE);
  uint8_t* mainL = ppu->fastLayer[0];
  uint8_t* subL = ppu->fastLayer[1];
  uint16_t* mainP = ppu->fastPixel[0];
  uint16_t* subP = ppu->fastPixel[1];
  ppu_fastScreenLine(ppu, mainE, mainN, y, mainL, mainP);
  bool subDone = false;  // worked out when first needed
  // Brightness: a 5-bit colour to 8 bits.
  uint8_t lut[64];
  for(int v = 0; v < 32; v++) lut[v] = (uint8_t) (((v << 3) | (v >> 2)) * ppu->brightness / 15);
  bool mathOn[7];
  for(int l = 0; l < 6; l++) mathOn[l] = ppu->mathEnabled[l];
  mathOn[6] = false;
  if(!(ppu->winValid & (1 << 5))) ppu_fillWindowStates(ppu, 5);
  const uint8_t* colorWin = ppu->winState[5];
  for(int x = ppu->lineLeft; x < ppu->lineRight; x++) {
    int ox = PPU_OBJX(x);
    if(ppu->objFlags && ppu->objAlpha[ox] > 0) {
      ppu->lineCaching = true;
      ppu_handlePixel(ppu, x, y);
      continue;
    }
    int pixel = mainP[ox];
    int mainLayer = mainL[ox];
    uint16_t color = ppu->cgram[pixel & 0xff];
    if(mainLayer == 4 && pixel < 0xc0) mainLayer = 6;
    int r = color & 0x1f, g = (color >> 5) & 0x1f, b = (color >> 10) & 0x1f;
    bool colorWindowState = colorWin[ox];
    if(ppu->clipMode == 3 || (ppu->clipMode == 2 && colorWindowState) || (ppu->clipMode == 1 && !colorWindowState)) {
      r = g = b = 0;
    }
    bool mathEnabled = mainLayer < 6 && mathOn[mainLayer] && !(
      ppu->preventMathMode == 3 ||
      (ppu->preventMathMode == 2 && colorWindowState) ||
      (ppu->preventMathMode == 1 && !colorWindowState)
    );
    if(mathEnabled) {
      int r2 = 0, g2 = 0, b2 = 0, secondLayer = 5;
      if(ppu->addSubscreen) {
        if(!subDone) {
          int subN = ppu_fastScreen(ppu, actMode, true, subE);
          ppu_fastScreenLine(ppu, subE, subN, y, subL, subP);
          subDone = true;
        }
        int sp = subP[ox];
        secondLayer = subL[ox];
        uint16_t c2 = ppu->cgram[sp & 0xff];
        r2 = c2 & 0x1f; g2 = (c2 >> 5) & 0x1f; b2 = (c2 >> 10) & 0x1f;
      }
      bool useSub = ppu->addSubscreen && secondLayer != 5;
      if(ppu->subtractColor) {
        r -= useSub ? r2 : ppu->fixedColorR;
        g -= useSub ? g2 : ppu->fixedColorG;
        b -= useSub ? b2 : ppu->fixedColorB;
      } else {
        r += useSub ? r2 : ppu->fixedColorR;
        g += useSub ? g2 : ppu->fixedColorG;
        b += useSub ? b2 : ppu->fixedColorB;
      }
      if(ppu->halfColor && (secondLayer != 5 || !ppu->addSubscreen)) {
        r >>= 1;
        g >>= 1;
        b >>= 1;
      }
      r = r > 31 ? 31 : r < 0 ? 0 : r;
      g = g > 31 ? 31 : g < 0 ? 0 : g;
      b = b > 31 ? 31 : b < 0 ? 0 : b;
    }
    if(ppu->lineOut) {
      ppu->lineOut[x - ppu->lineLeft] = (uint32_t) lut[r] << 16 | (uint32_t) lut[g] << 8 | lut[b];
    } else {
      uint8_t* px = &ppu->pixelBuffer[((y - 1) + (ppu->evenFrame ? 0 : 239)) * 2048 + x * 8 + ppu->pixelOutputFormat];
      px[0] = px[4] = lut[b];
      px[1] = px[5] = lut[g];
      px[2] = px[6] = lut[r];
    }
  }
  return true;
}

// Top Gear port: OAM entry i's size in pixels (for ppu_full.c).
int ppu_objSize(Ppu* ppu, int i) {
  return spriteSizes[ppu->objSize][(ppu->highOam[i >> 2] >> ((i & 3) * 2 + 1)) & 1];
}

// Top Gear port: whether BG layer has a pixel at x on line (for ppu_full.c).
bool ppu_bgOpaque(Ppu* ppu, int layer, int x, int line) {
  int lx = (x + ppu->bgLayer[layer].hScroll) & 0x3ff;
  int ly = (line + ppu->bgLayer[layer].vScroll) & 0x3ff;
  return ppu_getPixelForBgLayer(ppu, lx, ly, layer, false) || ppu_getPixelForBgLayer(ppu, lx, ly, layer, true);
}

// ... and which colour it has there (0: none).
int ppu_bgPixel(Ppu* ppu, int layer, int x, int line) {
  int lx = (x + ppu->bgLayer[layer].hScroll) & 0x3ff;
  int ly = (line + ppu->bgLayer[layer].vScroll) & 0x3ff;
  int front = ppu_getPixelForBgLayer(ppu, lx, ly, layer, true);
  return front ? front : ppu_getPixelForBgLayer(ppu, lx, ly, layer, false);
}

static void ppu_handleOPT(Ppu* ppu, int layer, int* lx, int* ly) {
  int x = *lx;
  int y = *ly;
  int column = 0;
  if(ppu->mode == 6) {
    column = ((x - (x & 0xf)) - ((ppu->bgLayer[layer].hScroll * 2) & 0xfff0)) >> 4;
  } else {
    column = ((x - (x & 0x7)) - (ppu->bgLayer[layer].hScroll & 0xfff8)) >> 3;
  }
  if(column > 0) {
    // fetch offset values from layer 3 tilemap
    int valid = layer == 0 ? 0x2000 : 0x4000;
    uint16_t hOffset = ppu_getOffsetValue(ppu, column - 1, 0);
    uint16_t vOffset = 0;
    if(ppu->mode == 4) {
      if(hOffset & 0x8000) {
        vOffset = hOffset;
        hOffset = 0;
      }
    } else {
      vOffset = ppu_getOffsetValue(ppu, column - 1, 1);
    }
    if(ppu->mode == 6) {
      // TODO: not sure if correct
      if(hOffset & valid) *lx = (((hOffset & 0x3f8) + (column * 8)) * 2) | (x & 0xf);
    } else {
      if(hOffset & valid) *lx = ((hOffset & 0x3f8) + (column * 8)) | (x & 0x7);
    }
    // TODO: not sure if correct for interlace
    if(vOffset & valid) *ly = (vOffset & 0x3ff) + (y - ppu->bgLayer[layer].vScroll);
  }
}

static uint16_t ppu_getOffsetValue(Ppu* ppu, int col, int row) {
  int x = col * 8 + ppu->bgLayer[2].hScroll;
  int y = row * 8 + ppu->bgLayer[2].vScroll;
  int tileBits = ppu->bgLayer[2].bigTiles ? 4 : 3;
  int tileHighBit = ppu->bgLayer[2].bigTiles ? 0x200 : 0x100;
  uint16_t tilemapAdr = ppu->bgLayer[2].tilemapAdr + (((y >> tileBits) & 0x1f) << 5 | ((x >> tileBits) & 0x1f));
  if((x & tileHighBit) && ppu->bgLayer[2].tilemapWider) tilemapAdr += 0x400;
  if((y & tileHighBit) && ppu->bgLayer[2].tilemapHigher) tilemapAdr += ppu->bgLayer[2].tilemapWider ? 0x800 : 0x400;
  return ppu->vram[tilemapAdr & 0x7fff];
}

static int ppu_getPixelForBgLayer(Ppu* ppu, int x, int y, int layer, bool priority) {
  // figure out address of tilemap word and read it
  bool wideTiles = ppu->bgLayer[layer].bigTiles || ppu->mode == 5 || ppu->mode == 6;
  int tileBitsX = wideTiles ? 4 : 3;
  int tileHighBitX = wideTiles ? 0x200 : 0x100;
  int tileBitsY = ppu->bgLayer[layer].bigTiles ? 4 : 3;
  int tileHighBitY = ppu->bgLayer[layer].bigTiles ? 0x200 : 0x100;
  uint16_t tilemapAdr = ppu->bgLayer[layer].tilemapAdr + (((y >> tileBitsY) & 0x1f) << 5 | ((x >> tileBitsX) & 0x1f));
  if((x & tileHighBitX) && ppu->bgLayer[layer].tilemapWider) tilemapAdr += 0x400;
  if((y & tileHighBitY) && ppu->bgLayer[layer].tilemapHigher) tilemapAdr += ppu->bgLayer[layer].tilemapWider ? 0x800 : 0x400;
  uint16_t tile = ppu->vram[tilemapAdr & 0x7fff];
  // check priority, get palette
  if(((bool) (tile & 0x2000)) != priority) return 0; // wrong priority
  if(ppu->lineCaching) {
    // The tile's row as last read on this line, or read whole now: what it gives depends
    // only on the tile word, y's place in it and which half of a wide tile x is in.
    uint8_t ySub = (uint8_t) (y & 0xf), xHalf = (uint8_t) (x & 8);
    if(!ppu->tileRow[layer].valid || ppu->tileRow[layer].tile != tile || ppu->tileRow[layer].ySub != ySub || ppu->tileRow[layer].xHalf != xHalf) {
      // As below, for all 8 pixels from one read of each bitplane.
      int paletteNum = (tile & 0x1c00) >> 10;
      int row = (tile & 0x8000) ? 7 - (y & 0x7) : (y & 0x7);
      int tileNum = tile & 0x3ff;
      if(wideTiles && (((bool) (x & 8)) ^ ((bool) (tile & 0x4000)))) tileNum += 1;
      if(ppu->bgLayer[layer].bigTiles && (((bool) (y & 8)) ^ ((bool) (tile & 0x8000)))) tileNum += 0x10;
      int bitDepth = bitDepthsPerMode[ppu->mode][layer];
      if(ppu->mode == 0) paletteNum += 8 * layer;
      int base = ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + row;
      uint32_t planes[4] = {ppu->vram[base & 0x7fff], 0, 0, 0};
      int paletteSize = 4;
      if(bitDepth > 2) { paletteSize = 16; planes[1] = ppu->vram[(base + 8) & 0x7fff]; }
      if(bitDepth > 4) { paletteSize = 256; planes[2] = ppu->vram[(base + 16) & 0x7fff]; planes[3] = ppu->vram[(base + 24) & 0x7fff]; }
      int planeCount = bitDepth / 2;
      for(int xx = 0; xx < 8; xx++) {
        int col = (tile & 0x4000) ? xx : 7 - xx;
        int pixel = 0;
        for(int k = 0; k < planeCount; k++) {
          pixel |= ((planes[k] >> col) & 1) << (2 * k);
          pixel |= ((planes[k] >> (8 + col)) & 1) << (2 * k + 1);
        }
        ppu->tileRow[layer].pix[xx] = (uint16_t) (pixel == 0 ? 0 : paletteSize * paletteNum + pixel);
      }
      ppu->tileRow[layer].valid = true;
      ppu->tileRow[layer].tile = tile;
      ppu->tileRow[layer].ySub = ySub;
      ppu->tileRow[layer].xHalf = xHalf;
    }
    return ppu->tileRow[layer].pix[x & 7];
  }
  int paletteNum = (tile & 0x1c00) >> 10;
  // figure out position within tile
  int row = (tile & 0x8000) ? 7 - (y & 0x7) : (y & 0x7);
  int col = (tile & 0x4000) ? (x & 0x7) : 7 - (x & 0x7);
  int tileNum = tile & 0x3ff;
  if(wideTiles) {
    // if unflipped right half of tile, or flipped left half of tile
    if(((bool) (x & 8)) ^ ((bool) (tile & 0x4000))) tileNum += 1;
  }
  if(ppu->bgLayer[layer].bigTiles) {
    // if unflipped bottom half of tile, or flipped upper half of tile
    if(((bool) (y & 8)) ^ ((bool) (tile & 0x8000))) tileNum += 0x10;
  }
  // read tiledata, ajust palette for mode 0
  int bitDepth = bitDepthsPerMode[ppu->mode][layer];
  if(ppu->mode == 0) paletteNum += 8 * layer;
  // plane 1 (always)
  int paletteSize = 4;
  uint16_t plane1 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + row) & 0x7fff];
  int pixel = (plane1 >> col) & 1;
  pixel |= ((plane1 >> (8 + col)) & 1) << 1;
  // plane 2 (for 4bpp, 8bpp)
  if(bitDepth > 2) {
    paletteSize = 16;
    uint16_t plane2 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 8 + row) & 0x7fff];
    pixel |= ((plane2 >> col) & 1) << 2;
    pixel |= ((plane2 >> (8 + col)) & 1) << 3;
  }
  // plane 3 & 4 (for 8bpp)
  if(bitDepth > 4) {
    paletteSize = 256;
    uint16_t plane3 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 16 + row) & 0x7fff];
    pixel |= ((plane3 >> col) & 1) << 4;
    pixel |= ((plane3 >> (8 + col)) & 1) << 5;
    uint16_t plane4 = ppu->vram[(ppu->bgLayer[layer].tileAdr + ((tileNum & 0x3ff) * 4 * bitDepth) + 24 + row) & 0x7fff];
    pixel |= ((plane4 >> col) & 1) << 6;
    pixel |= ((plane4 >> (8 + col)) & 1) << 7;
  }
  // return cgram index, or 0 if transparent, palette number in bits 10-8 for 8-color layers
  return pixel == 0 ? 0 : paletteSize * paletteNum + pixel;
}

static void ppu_calculateMode7Starts(Ppu* ppu, int y) {
  // expand 13-bit values to signed values
  int hScroll = ((int16_t) (ppu->m7matrix[6] << 3)) >> 3;
  int vScroll = ((int16_t) (ppu->m7matrix[7] << 3)) >> 3;
  int xCenter = ((int16_t) (ppu->m7matrix[4] << 3)) >> 3;
  int yCenter = ((int16_t) (ppu->m7matrix[5] << 3)) >> 3;
  // do calculation
  int clippedH = hScroll - xCenter;
  int clippedV = vScroll - yCenter;
  clippedH = (clippedH & 0x2000) ? (clippedH | ~1023) : (clippedH & 1023);
  clippedV = (clippedV & 0x2000) ? (clippedV | ~1023) : (clippedV & 1023);
  if(ppu->bgLayer[0].mosaicEnabled && ppu->mosaicSize > 1) {
    y -= (y - ppu->mosaicStartLine) % ppu->mosaicSize;
  }
  uint8_t ry = ppu->m7yFlip ? 255 - y : y;
  ppu->m7startX = (
    ((ppu->m7matrix[0] * clippedH) & ~63) +
    ((ppu->m7matrix[1] * ry) & ~63) +
    ((ppu->m7matrix[1] * clippedV) & ~63) +
    (xCenter << 8)
  );
  ppu->m7startY = (
    ((ppu->m7matrix[2] * clippedH) & ~63) +
    ((ppu->m7matrix[3] * ry) & ~63) +
    ((ppu->m7matrix[3] * clippedV) & ~63) +
    (yCenter << 8)
  );
}

static int ppu_getPixelForMode7(Ppu* ppu, int x, int layer, bool priority) {
  uint8_t rx = ppu->m7xFlip ? 255 - x : x;
  int xPos = (ppu->m7startX + ppu->m7matrix[0] * rx) >> 8;
  int yPos = (ppu->m7startY + ppu->m7matrix[2] * rx) >> 8;
  bool outsideMap = xPos < 0 || xPos >= 1024 || yPos < 0 || yPos >= 1024;
  xPos &= 0x3ff;
  yPos &= 0x3ff;
  if(!ppu->m7largeField) outsideMap = false;
  uint8_t tile = outsideMap ? 0 : ppu->vram[(yPos >> 3) * 128 + (xPos >> 3)] & 0xff;
  uint8_t pixel = outsideMap && !ppu->m7charFill ? 0 : ppu->vram[tile * 64 + (yPos & 7) * 8 + (xPos & 7)] >> 8;
  if(layer == 1) {
    if(((bool) (pixel & 0x80)) != priority) return 0;
    return pixel & 0x7f;
  }
  return pixel;
}

// Top Gear port: an edge for wide lines (see window1leftW).
static int16_t ppu_wideEdge(Ppu* ppu, uint8_t val, bool left) {
  int32_t at = ppu->snes->dmaWram;
  if(ppu->winWide && at >= 0 && ppu->winKey[at] == (0x100 | val)) return ppu->winWide[at];
  if(left) return val == 0 ? -0x8000 : val;
  return val == 255 ? 0x7fff : val;
}

static bool ppu_getWindowStateWide(Ppu* ppu, int layer, int x) {
  const WindowLayer* wl = &ppu->windowLayer[layer];
  if(!wl->window1enabled && !wl->window2enabled) return false;
  bool test1 = x >= ppu->window1leftW && x <= ppu->window1rightW;
  bool test2 = x >= ppu->window2leftW && x <= ppu->window2rightW;
  if(wl->window1inversed) test1 = !test1;
  if(wl->window2inversed) test2 = !test2;
  if(!wl->window2enabled) return test1;
  if(!wl->window1enabled) return test2;
  switch(wl->maskLogic) {
    case 0: return test1 || test2;
    case 1: return test1 && test2;
    case 2: return test1 != test2;
    case 3: return test1 == test2;
  }
  return false;
}

static bool ppu_windowStateAt(Ppu* ppu, int layer, int x);

// Every x where a window's state can change on this line: its edges, both as set and as
// widened (see window1leftW), and the edges wide lines take them from.
__attribute__((noinline)) static void ppu_fillWindowStates(Ppu* ppu, int layer) {
  int left = ppu->lineLeft, right = ppu->lineRight;
  int edge = ppu->winEdge;
  int at[16], n = 0;
  int cand[] = {ppu->window1left, ppu->window1right + 1, ppu->window2left, ppu->window2right + 1,
                ppu->window1leftW, ppu->window1rightW + 1, ppu->window2leftW, ppu->window2rightW + 1, edge, 256 - edge};
  at[n++] = left;
  for(size_t i = 0; i < sizeof(cand) / sizeof(cand[0]); i++) if(cand[i] > left && cand[i] < right) at[n++] = cand[i];
  for(int i = 1; i < n; i++) for(int j = i; j > 0 && at[j - 1] > at[j]; j--) { int t = at[j]; at[j] = at[j - 1]; at[j - 1] = t; }
  at[n] = right;
  uint8_t* out = ppu->winState[layer];
  for(int i = 0; i < n; i++) {
    if(at[i + 1] <= at[i]) continue;
    memset(out + PPU_OBJX(at[i]), ppu_windowStateAt(ppu, layer, at[i]), (size_t) (at[i + 1] - at[i]));
  }
  ppu->winValid |= (uint8_t) (1 << layer);
}

static inline bool ppu_getWindowState(Ppu* ppu, int layer, int x) {
  if(!ppu->lineCaching) return ppu_windowStateAt(ppu, layer, x);
  if(!(ppu->winValid & (1 << layer))) ppu_fillWindowStates(ppu, layer);
  return ppu->winState[layer][PPU_OBJX(x)];
}

static bool ppu_windowStateAt(Ppu* ppu, int layer, int x) {
  // Wide lines with no inset (the same as below where no edge came from the port).
  if(ppu->lineLeft < 0 && ppu->winEdge == 0 && ppu->winWide) return ppu_getWindowStateWide(ppu, layer, x);
  // Top Gear port: wide lines carry on the windows at the edges (Top Gear 3000 draws a
  // one-pixel border there with them, so it takes them from just inside).
  // The border's own columns get the same, as its HUD layer has moved out to the new edges.
  int edge = ppu->lineLeft < 0 ? ppu->winEdge : 0;
  if(x < edge) x = edge;
  if(x > 255 - edge) x = 255 - edge;
  if(!ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    return false;
  }
  if(ppu->windowLayer[layer].window1enabled && !ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window1left && x <= ppu->window1right;
    return ppu->windowLayer[layer].window1inversed ? !test : test;
  }
  if(!ppu->windowLayer[layer].window1enabled && ppu->windowLayer[layer].window2enabled) {
    bool test = x >= ppu->window2left && x <= ppu->window2right;
    return ppu->windowLayer[layer].window2inversed ? !test : test;
  }
  bool test1 = x >= ppu->window1left && x <= ppu->window1right;
  bool test2 = x >= ppu->window2left && x <= ppu->window2right;
  if(ppu->windowLayer[layer].window1inversed) test1 = !test1;
  if(ppu->windowLayer[layer].window2inversed) test2 = !test2;
  switch(ppu->windowLayer[layer].maskLogic) {
    case 0: return test1 || test2;
    case 1: return test1 && test2;
    case 2: return test1 != test2;
    case 3: return test1 == test2;
  }
  return false;
}

// Top Gear 2's rain hides its map from the main screen with a window and shows it by taking
// the subscreen's copy away from the picture. So a HUD pixel that the wide and full views
// move has to be windowed where it came from (the fix is Top Gear PC 2.3.0's): what the
// windows do to the HUD's layer at column x of the line now loaded, as the game set them.
int32_t ppu_hudWindows(Ppu* ppu, int x) {
  int l = ppu->hudLayer, left = ppu->lineLeft, edge = ppu->winEdge;
  ppu->lineLeft = 0;
  x = x < edge ? edge : x > 255 - edge ? 255 - edge : x;
  bool in = ppu_windowStateAt(ppu, l, x);
  ppu->lineLeft = (int16_t) left;
  return in ? (ppu->layer[l].mainScreenWindowed ? PPU_HUD_MAIN_HIDDEN : 0) | (ppu->layer[l].subScreenWindowed ? PPU_HUD_SUB_HIDDEN : 0) : 0;
}

// The extra entries of the list whose first entry is at low RAM address adr (widescreen).
static void ppu_loadExtras(Ppu* ppu, bool lowRam, uint16_t adr) {
  int had = ppu->objExtras;
  ppu->objExtras = 0;
  const PpuObjExtra* e = NULL;
  for(int k = 0; lowRam && ppu->objExtra && k < PPU_EXTRA_LISTS; k++)
    if(ppu->objExtra[k].at == adr && ppu->objExtra[k].n) e = &ppu->objExtra[k];
  int n = e ? (e->n < PPU_EXTRA_OBJS ? e->n : PPU_EXTRA_OBJS) : 0;
  for(int k = 0; k < (n > had ? n : had); k++) {
    int i = 128 + k;
    bool on = k < n;
    ppu->oam[i * 2] = on ? e->oam[k * 2] : 0xe0e0;
    ppu->oam[i * 2 + 1] = on ? e->oam[k * 2 + 1] : 0;
    uint8_t bits = (uint8_t) (3 << ((i & 3) * 2));
    ppu->highOam[i >> 2] = (uint8_t) ((ppu->highOam[i >> 2] & ~bits) | ((on ? e->high[k] & 3 : 0) << ((i & 3) * 2)));
    ppu->objGround[i] = on ? e->ground[k] : PPU_NO_GROUND;
    ppu->objFlag[i] = on ? e->flag[k] : 0;
    ppu->objIdent[i] = on ? e->ident[k] : 0;
    ppu->objAnchorX[i] = on ? e->anchorX[k] : 0;
    ppu->objAnchorY[i] = on ? e->anchorY[k] : 0;
  }
  ppu->objExtras = (uint8_t) n;
}

// An OAM byte about to be written by DMA from bank:adr: at the start of an entry, the
// entry takes what the port recorded for that address.
void ppu_tagObj(Ppu* ppu, uint8_t bank, uint16_t adr) {
  if(ppu->oamInHigh || ppu->oamSecondWrite || (ppu->oamAdr & 1)) return;
  bool lowRam = (bank == 0x7e || ((bank & 0x40) == 0 && (bank & 0x7f) < 0x40)) && adr < 0x2000;
  if(ppu->oamAdr == 0 && (ppu->objExtra || ppu->objExtras)) ppu_loadExtras(ppu, lowRam, adr);
  ppu->objGround[ppu->oamAdr >> 1] = lowRam && ppu->objGrounds ? ppu->objGrounds[adr] : PPU_NO_GROUND;
  ppu->objFlag[ppu->oamAdr >> 1] = lowRam && ppu->objFlags ? ppu->objFlags[adr] : 0;
  bool ident = lowRam && ppu->objIdents;
  ppu->objIdent[ppu->oamAdr >> 1] = ident ? ppu->objIdents[adr] : 0;
  ppu->objAnchorX[ppu->oamAdr >> 1] = ident ? ppu->objAnchorXs[adr] : 0;
  ppu->objAnchorY[ppu->oamAdr >> 1] = ident ? ppu->objAnchorYs[adr] : 0;
}

// A byte of a BG3 horizontal scroll about to be written by HDMA from bank:adr: at the
// start of a line's scroll entry, the line takes that entry's road depth.
void ppu_tagLine(Ppu* ppu, uint8_t bank, uint16_t adr) {
  bool lowRam = (bank == 0x7e || ((bank & 0x40) == 0 && (bank & 0x7f) < 0x40)) && adr < 0x2000;
  if(!lowRam || ppu->lineDepths[adr] == PPU_NOT_ENTRY) return;
  ppu->lineDepth = ppu->lineDepths[adr];
  ppu->lineCam = ppu->lineCams[adr];
}

// Top Gear port: a sprite's x. On a wide line, x up to its right edge counts as on the
// right rather than wrapping to the left, and the HUD's sprites move out with the HUD.
static int ppu_spriteX(Ppu* ppu, int index) {
  int x = ppu->oam[index] & 0xff;
  x |= ((ppu->highOam[index >> 3] >> (index & 7)) & 1) << 8;
  if(x >= (ppu->lineRight > 256 && !(ppu->objFlag[index >> 1] & PPU_OBJ_LEFT) ? ppu->lineRight : 256)) x -= 512;
  if(ppu->hudLine && index < 256 && ppu->objGround[index >> 1] == PPU_NO_GROUND) x += ppu->objHudDx[index >> 1];
  return x;
}

static void ppu_evaluateSprites(Ppu* ppu, int line) {
  // TODO: rectangular sprites, wierdness with sprites at -256
  // Top Gear port: a wide line has room for more sprites
  bool wide = ppu->lineRight - ppu->lineLeft > 256;
  // The game rotates sprite priority every frame so that, past the 32-sprite limit,
  // different sprites drop out each frame. A wide line has no such limit, so it keeps the
  // list's own order (nearest first) and far cars never cover near ones.
  // The extra entries (from 128 on) only on wide lines; index counts words of OAM, and on a
  // narrow line it wraps round within the 128 as on the SNES.
  int index = ppu->objPriority && !wide ? (ppu->oamAdr & 0xfe) : 0;
  int count = wide ? ppu_objCount(ppu) : 128;
  int spritesFound = 0;
  int tilesFound = 0;
  int maxSprites = wide ? PPU_OBJS : 32, maxTiles = wide ? 1024 : 34;
  int foundSprites[PPU_OBJS] = {};
  // iterate over oam to find sprites in range
  for(int i = 0; i < count; i++) {
    uint8_t y = ppu->oam[index] >> 8;
    // check if the sprite is on this line and get the sprite size
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int spriteHeight = ppu->objInterlace ? spriteSize / 2 : spriteSize;
    if(row < spriteHeight && !(wide && (ppu->objFlag[index >> 1] & PPU_OBJ_BLANK))) {
      // in y-range, get the x location, using the high bit as well
      int x = ppu_spriteX(ppu, index);
      // if in x-range, record
      if(x > ppu->lineLeft - spriteSize && x < ppu->lineRight) {
        // break if we found 32 sprites already
        spritesFound++;
        if(spritesFound > maxSprites) {
          ppu->rangeOver = true;
          spritesFound = maxSprites;
          break;
        }
        foundSprites[spritesFound - 1] = index;
      }
    }
    index += 2;
    if(!wide) index &= 0xff;
  }
  // Top Gear port: in the enhanced views, nearer objects always cover farther ones. The
  // game's own list isn't strictly in depth order (at some starting grids bits of far cars
  // show over near ones, on the console too), so sort by the line each object stands on:
  // objects without one (the HUD, messages) stay in front, then nearest first.
  if(wide || ppu->fullComposing) {
    for(int i = 1; i < spritesFound; i++) {
      int e = foundSprites[i];
      int g = ppu->objGround[e >> 1];
      int key = g == PPU_NO_GROUND ? 0x7fff : g;
      int j = i;
      while(j > 0) {
        int pg = ppu->objGround[foundSprites[j - 1] >> 1];
        int pkey = pg == PPU_NO_GROUND ? 0x7fff : pg;
        if(pkey >= key) break;
        foundSprites[j] = foundSprites[j - 1];
        j--;
      }
      foundSprites[j] = e;
    }
  }
  // iterate over found sprites backwards to fetch max 34 tile slivers
  for(int i = spritesFound; i > 0; i--) {
    index = foundSprites[i - 1];
    uint8_t y = ppu->oam[index] >> 8;
    uint8_t row = line - y;
    int spriteSize = spriteSizes[ppu->objSize][(ppu->highOam[index >> 3] >> ((index & 7) + 1)) & 1];
    int x = ppu_spriteX(ppu, index);
    if(x > ppu->lineLeft - spriteSize) {
      // update row according to obj-interlace
      if(ppu->objInterlace) row = row * 2 + (ppu->evenFrame ? 0 : 1);
      // get some data for the sprite and y-flip row if needed
      int tile = ppu->oam[index + 1] & 0xff;
      int palette = (ppu->oam[index + 1] & 0xe00) >> 9;
      bool hFlipped = ppu->oam[index + 1] & 0x4000;
      if(ppu->oam[index + 1] & 0x8000) row = spriteSize - 1 - row;
      // fetch all tiles in x-range
      for(int col = 0; col < spriteSize; col += 8) {
        if(col + x > ppu->lineLeft - 8 && col + x < ppu->lineRight) {
          // break if we found > 34 8*1 slivers already
          tilesFound++;
          if(tilesFound > maxTiles) {
            ppu->timeOver = true;
            break;
          }
          // figure out which tile this uses, looping within 16x16 pages, and get it's data
          int usedCol = hFlipped ? spriteSize - 1 - col : col;
          uint8_t usedTile = (((tile >> 4) + (row / 8)) << 4) | (((tile & 0xf) + (usedCol / 8)) & 0xf);
          uint16_t objAdr = (ppu->oam[index + 1] & 0x100) ? ppu->objTileAdr2 : ppu->objTileAdr1;
          uint16_t plane1 = ppu->vram[(objAdr + usedTile * 16 + (row & 0x7)) & 0x7fff];
          uint16_t plane2 = ppu->vram[(objAdr + usedTile * 16 + 8 + (row & 0x7)) & 0x7fff];
          // go over each pixel
          for(int px = 0; px < 8; px++) {
            int shift = hFlipped ? px : 7 - px;
            int pixel = (plane1 >> shift) & 1;
            pixel |= ((plane1 >> (8 + shift)) & 1) << 1;
            pixel |= ((plane2 >> shift) & 1) << 2;
            pixel |= ((plane2 >> (8 + shift)) & 1) << 3;
            // draw it in the buffer if there is a pixel here
            int screenCol = col + x + px;
            if(pixel > 0 && screenCol >= ppu->lineLeft && screenCol < ppu->lineRight) {
              int ox = PPU_OBJX(screenCol);
              ppu->objPixelBuffer[ox] = 0x80 + 16 * palette + pixel;
              ppu->objPriorityBuffer[ox] = (ppu->oam[index + 1] & 0x3000) >> 12;
              ppu->objAlpha[ox] = 0;
              if(ppu->objFlag[index >> 1] & PPU_OBJ_GHOST) {
                // Top Gear port: the ghost car, see-through
                uint16_t c = ppu->cgram[ppu->objPixelBuffer[ox]];
                ppu->objR[ox] = c & 0x1f;
                ppu->objG[ox] = (c >> 5) & 0x1f;
                ppu->objB[ox] = (c >> 10) & 0x1f;
                ppu->objAlpha[ox] = PPU_GHOST_ALPHA;
              }
            }
          }
        }
      }
      if(tilesFound > maxTiles) break; // break out of sprite-loop if max tiles found
    }
  }
}

static uint16_t ppu_getVramRemap(Ppu* ppu) {
  uint16_t adr = ppu->vramPointer;
  switch(ppu->vramRemapMode) {
    case 0: return adr;
    case 1: return (adr & 0xff00) | ((adr & 0xe0) >> 5) | ((adr & 0x1f) << 3);
    case 2: return (adr & 0xfe00) | ((adr & 0x1c0) >> 6) | ((adr & 0x3f) << 3);
    case 3: return (adr & 0xfc00) | ((adr & 0x380) >> 7) | ((adr & 0x7f) << 3);
  }
  return adr;
}

uint8_t ppu_read(Ppu* ppu, uint8_t adr) {
  switch(adr) {
    case 0x04: case 0x14: case 0x24:
    case 0x05: case 0x15: case 0x25:
    case 0x06: case 0x16: case 0x26:
    case 0x08: case 0x18: case 0x28:
    case 0x09: case 0x19: case 0x29:
    case 0x0a: case 0x1a: case 0x2a: {
      return ppu->ppu1openBus;
    }
    case 0x34:
    case 0x35:
    case 0x36: {
      int result = ppu->m7matrix[0] * (ppu->m7matrix[1] >> 8);
      ppu->ppu1openBus = (result >> (8 * (adr - 0x34))) & 0xff;
      return ppu->ppu1openBus;
    }
    case 0x37: {
      // TODO: only when ppulatch is set
      ppu->hCount = ppu->snes->hPos / 4;
      ppu->vCount = ppu->snes->vPos;
      ppu->countersLatched = true;
      return ppu->snes->openBus;
    }
    case 0x38: {
      uint8_t ret = 0;
      if(ppu->oamInHigh) {
        ret = ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite];
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ret = ppu->oam[ppu->oamAdr] & 0xff;
        } else {
          ret = ppu->oam[ppu->oamAdr++] >> 8;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      ppu->ppu1openBus = ret;
      return ret;
    }
    case 0x39: {
      uint16_t val = ppu->vramReadBuffer;
      if(!ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val & 0xff;
      return val & 0xff;
    }
    case 0x3a: {
      uint16_t val = ppu->vramReadBuffer;
      if(ppu->vramIncrementOnHigh) {
        ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
        ppu->vramPointer += ppu->vramIncrement;
      }
      ppu->ppu1openBus = val >> 8;
      return val >> 8;
    }
    case 0x3b: {
      uint8_t ret = 0;
      if(!ppu->cgramSecondWrite) {
        ret = ppu->cgram[ppu->cgramPointer] & 0xff;
      } else {
        ret = ((ppu->cgram[ppu->cgramPointer++] >> 8) & 0x7f) | (ppu->ppu2openBus & 0x80);
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      ppu->ppu2openBus = ret;
      return ret;
    }
    case 0x3c: {
      uint8_t val = 0;
      if(ppu->hCountSecond) {
        val = ((ppu->hCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->hCount & 0xff;
      }
      ppu->hCountSecond = !ppu->hCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3d: {
      uint8_t val = 0;
      if(ppu->vCountSecond) {
        val = ((ppu->vCount >> 8) & 1) | (ppu->ppu2openBus & 0xfe);
      } else {
        val = ppu->vCount & 0xff;
      }
      ppu->vCountSecond = !ppu->vCountSecond;
      ppu->ppu2openBus = val;
      return val;
    }
    case 0x3e: {
      uint8_t val = 0x1; // ppu1 version (4 bit)
      val |= ppu->ppu1openBus & 0x10;
      val |= ppu->rangeOver << 6;
      val |= ppu->timeOver << 7;
      ppu->ppu1openBus = val;
      return val;
    }
    case 0x3f: {
      uint8_t val = 0x3; // ppu2 version (4 bit)
      val |= ppu->snes->palTiming << 4; // ntsc/pal
      val |= ppu->ppu2openBus & 0x20;
      val |= ppu->countersLatched << 6;
      val |= ppu->evenFrame << 7;
      ppu->countersLatched = false; // TODO: only when ppulatch is set
      ppu->hCountSecond = false;
      ppu->vCountSecond = false;
      ppu->ppu2openBus = val;
      return val;
    }
    default: {
      return ppu->snes->openBus;
    }
  }
}

void ppu_write(Ppu* ppu, uint8_t adr, uint8_t val) {
  switch(adr) {
    case 0x00: {
      // TODO: oam address reset when written on first line of vblank, (and when forced blank is disabled?)
      ppu->brightness = val & 0xf;
      ppu->forcedBlank = val & 0x80;
      break;
    }
    case 0x01: {
      ppu->objSize = val >> 5;
      ppu->objTileAdr1 = (val & 7) << 13;
      ppu->objTileAdr2 = ppu->objTileAdr1 + (((val & 0x18) + 8) << 9);
      break;
    }
    case 0x02: {
      ppu->oamAdr = val;
      ppu->oamAdrWritten = ppu->oamAdr;
      ppu->oamInHigh = ppu->oamInHighWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x03: {
      ppu->objPriority = val & 0x80;
      ppu->oamInHigh = val & 1;
      ppu->oamInHighWritten = ppu->oamInHigh;
      ppu->oamAdr = ppu->oamAdrWritten;
      ppu->oamSecondWrite = false;
      break;
    }
    case 0x04: {
      if(ppu->oamInHigh) {
        ppu->highOam[((ppu->oamAdr & 0xf) << 1) | ppu->oamSecondWrite] = val;
        if(ppu->oamSecondWrite) {
          ppu->oamAdr++;
          if(ppu->oamAdr == 0) ppu->oamInHigh = false;
        }
      } else {
        if(!ppu->oamSecondWrite) {
          ppu->oamBuffer = val;
        } else {
          ppu->oam[ppu->oamAdr++] = (val << 8) | ppu->oamBuffer;
          if(ppu->oamAdr == 0) ppu->oamInHigh = true;
        }
      }
      ppu->oamSecondWrite = !ppu->oamSecondWrite;
      break;
    }
    case 0x05: {
      ppu->mode = val & 0x7;
      ppu->bg3priority = val & 0x8;
      ppu->bgLayer[0].bigTiles = val & 0x10;
      ppu->bgLayer[1].bigTiles = val & 0x20;
      ppu->bgLayer[2].bigTiles = val & 0x40;
      ppu->bgLayer[3].bigTiles = val & 0x80;
      break;
    }
    case 0x06: {
      // TODO: mosaic line reset specifics
      ppu->bgLayer[0].mosaicEnabled = val & 0x1;
      ppu->bgLayer[1].mosaicEnabled = val & 0x2;
      ppu->bgLayer[2].mosaicEnabled = val & 0x4;
      ppu->bgLayer[3].mosaicEnabled = val & 0x8;
      ppu->mosaicSize = (val >> 4) + 1;
      ppu->mosaicStartLine = ppu->snes->vPos;
      break;
    }
    case 0x07:
    case 0x08:
    case 0x09:
    case 0x0a: {
      ppu->bgLayer[adr - 7].tilemapWider = val & 0x1;
      ppu->bgLayer[adr - 7].tilemapHigher = val & 0x2;
      ppu->bgLayer[adr - 7].tilemapAdr = (val & 0xfc) << 8;
      break;
    }
    case 0x0b: {
      ppu->bgLayer[0].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[1].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0c: {
      ppu->bgLayer[2].tileAdr = (val & 0xf) << 12;
      ppu->bgLayer[3].tileAdr = (val & 0xf0) << 8;
      break;
    }
    case 0x0d: {
      ppu->m7matrix[6] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-HOFS
    }
    case 0x0f:
    case 0x11:
    case 0x13: {
      ppu->bgLayer[(adr - 0xd) / 2].hScroll = ((val << 8) | (ppu->scrollPrev & 0xf8) | (ppu->scrollPrev2 & 0x7)) & 0x3ff;
      ppu->scrollPrev = val;
      ppu->scrollPrev2 = val;
      break;
    }
    case 0x0e: {
      ppu->m7matrix[7] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      // fallthrough to normal layer BG-VOFS
    }
    case 0x10:
    case 0x12:
    case 0x14: {
      ppu->bgLayer[(adr - 0xe) / 2].vScroll = ((val << 8) | ppu->scrollPrev) & 0x3ff;
      ppu->scrollPrev = val;
      break;
    }
    case 0x15: {
      if((val & 3) == 0) {
        ppu->vramIncrement = 1;
      } else if((val & 3) == 1) {
        ppu->vramIncrement = 32;
      } else {
        ppu->vramIncrement = 128;
      }
      ppu->vramRemapMode = (val & 0xc) >> 2;
      ppu->vramIncrementOnHigh = val & 0x80;
      break;
    }
    case 0x16: {
      ppu->vramPointer = (ppu->vramPointer & 0xff00) | val;
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x17: {
      ppu->vramPointer = (ppu->vramPointer & 0x00ff) | (val << 8);
      ppu->vramReadBuffer = ppu->vram[ppu_getVramRemap(ppu) & 0x7fff];
      break;
    }
    case 0x18: {
      // TODO: vram access during rendering (also cgram and oam)
      uint16_t vramAdr = ppu_getVramRemap(ppu);
      ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0xff00) | val;
      if(!ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x19: {
      uint16_t vramAdr = ppu_getVramRemap(ppu);
      ppu->vram[vramAdr & 0x7fff] = (ppu->vram[vramAdr & 0x7fff] & 0x00ff) | (val << 8);
      if(ppu->vramIncrementOnHigh) ppu->vramPointer += ppu->vramIncrement;
      break;
    }
    case 0x1a: {
      ppu->m7largeField = val & 0x80;
      ppu->m7charFill = val & 0x40;
      ppu->m7yFlip = val & 0x2;
      ppu->m7xFlip = val & 0x1;
      break;
    }
    case 0x1b:
    case 0x1c:
    case 0x1d:
    case 0x1e: {
      ppu->m7matrix[adr - 0x1b] = (val << 8) | ppu->m7prev;
      ppu->m7prev = val;
      break;
    }
    case 0x1f:
    case 0x20: {
      ppu->m7matrix[adr - 0x1b] = ((val << 8) | ppu->m7prev) & 0x1fff;
      ppu->m7prev = val;
      break;
    }
    case 0x21: {
      ppu->cgramPointer = val;
      ppu->cgramSecondWrite = false;
      break;
    }
    case 0x22: {
      if(!ppu->cgramSecondWrite) {
        ppu->cgramBuffer = val;
      } else {
        ppu->cgram[ppu->cgramPointer++] = (val << 8) | ppu->cgramBuffer;
      }
      ppu->cgramSecondWrite = !ppu->cgramSecondWrite;
      break;
    }
    case 0x23:
    case 0x24:
    case 0x25: {
      ppu->windowLayer[(adr - 0x23) * 2].window1inversed = val & 0x1;
      ppu->windowLayer[(adr - 0x23) * 2].window1enabled = val & 0x2;
      ppu->windowLayer[(adr - 0x23) * 2].window2inversed = val & 0x4;
      ppu->windowLayer[(adr - 0x23) * 2].window2enabled = val & 0x8;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1inversed = val & 0x10;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window1enabled = val & 0x20;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2inversed = val & 0x40;
      ppu->windowLayer[(adr - 0x23) * 2 + 1].window2enabled = val & 0x80;
      break;
    }
    case 0x26: {
      ppu->window1left = val;
      ppu->window1leftW = ppu_wideEdge(ppu, val, true);
      break;
    }
    case 0x27: {
      ppu->window1right = val;
      ppu->window1rightW = ppu_wideEdge(ppu, val, false);
      break;
    }
    case 0x28: {
      ppu->window2left = val;
      ppu->window2leftW = ppu_wideEdge(ppu, val, true);
      break;
    }
    case 0x29: {
      ppu->window2right = val;
      ppu->window2rightW = ppu_wideEdge(ppu, val, false);
      break;
    }
    case 0x2a: {
      ppu->windowLayer[0].maskLogic = val & 0x3;
      ppu->windowLayer[1].maskLogic = (val >> 2) & 0x3;
      ppu->windowLayer[2].maskLogic = (val >> 4) & 0x3;
      ppu->windowLayer[3].maskLogic = (val >> 6) & 0x3;
      break;
    }
    case 0x2b: {
      ppu->windowLayer[4].maskLogic = val & 0x3;
      ppu->windowLayer[5].maskLogic = (val >> 2) & 0x3;
      break;
    }
    case 0x2c: {
      ppu->layer[0].mainScreenEnabled = val & 0x1;
      ppu->layer[1].mainScreenEnabled = val & 0x2;
      ppu->layer[2].mainScreenEnabled = val & 0x4;
      ppu->layer[3].mainScreenEnabled = val & 0x8;
      ppu->layer[4].mainScreenEnabled = val & 0x10;
      break;
    }
    case 0x2d: {
      ppu->layer[0].subScreenEnabled = val & 0x1;
      ppu->layer[1].subScreenEnabled = val & 0x2;
      ppu->layer[2].subScreenEnabled = val & 0x4;
      ppu->layer[3].subScreenEnabled = val & 0x8;
      ppu->layer[4].subScreenEnabled = val & 0x10;
      break;
    }
    case 0x2e: {
      ppu->layer[0].mainScreenWindowed = val & 0x1;
      ppu->layer[1].mainScreenWindowed = val & 0x2;
      ppu->layer[2].mainScreenWindowed = val & 0x4;
      ppu->layer[3].mainScreenWindowed = val & 0x8;
      ppu->layer[4].mainScreenWindowed = val & 0x10;
      break;
    }
    case 0x2f: {
      ppu->layer[0].subScreenWindowed = val & 0x1;
      ppu->layer[1].subScreenWindowed = val & 0x2;
      ppu->layer[2].subScreenWindowed = val & 0x4;
      ppu->layer[3].subScreenWindowed = val & 0x8;
      ppu->layer[4].subScreenWindowed = val & 0x10;
      break;
    }
    case 0x30: {
      ppu->directColor = val & 0x1;
      ppu->addSubscreen = val & 0x2;
      ppu->preventMathMode = (val & 0x30) >> 4;
      ppu->clipMode = (val & 0xc0) >> 6;
      break;
    }
    case 0x31: {
      ppu->subtractColor = val & 0x80;
      ppu->halfColor = val & 0x40;
      for(int i = 0; i < 6; i++) {
        ppu->mathEnabled[i] = val & (1 << i);
      }
      break;
    }
    case 0x32: {
      if(val & 0x80) ppu->fixedColorB = val & 0x1f;
      if(val & 0x40) ppu->fixedColorG = val & 0x1f;
      if(val & 0x20) ppu->fixedColorR = val & 0x1f;
      break;
    }
    case 0x33: {
      ppu->interlace = val & 0x1;
      ppu->objInterlace = val & 0x2;
      ppu->overscan = val & 0x4;
      ppu->pseudoHires = val & 0x8;
      ppu->m7extBg = val & 0x40;
      break;
    }
    default: {
      break;
    }
  }
}

void ppu_putPixels(Ppu* ppu, uint8_t* pixels) {
  for(int y = 0; y < (ppu->frameOverscan ? 239 : 224); y++) {
    int dest = y * 2 + (ppu->frameOverscan ? 2 : 16);
    int y1 = y, y2 = y + 239;
    if(!ppu->frameInterlace) {
      y1 = y + (ppu->evenFrame ? 0 : 239);
      y2 = y1;
    }
    memcpy(pixels + (dest * 2048), &ppu->pixelBuffer[y1 * 2048], 2048);
    memcpy(pixels + ((dest + 1) * 2048), &ppu->pixelBuffer[y2 * 2048], 2048);
  }
  // clear top 2 lines, and following 14 and last 16 lines if not overscanning
  memset(pixels, 0, 2048 * 2);
  if(!ppu->frameOverscan) {
    memset(pixels + (2 * 2048), 0, 2048 * 14);
    memset(pixels + (464 * 2048), 0, 2048 * 16);
  }
}
