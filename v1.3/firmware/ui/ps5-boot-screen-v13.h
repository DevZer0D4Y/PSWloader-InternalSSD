/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * PSWloader v1.3 Fullscreen Ambient-Blush Boot Screen (no window/box, adapts cleanly to every monitor):
 *   - Deep charcoal canvas (#0D1016) with dual radial PSWloader Blue (#3A86E0) ambient blush aura
 *   - Seamless alpha-blended 4x-SSAA PSWloader SVG Logo + bold "PSWloader" wordmark (ps5-boot-logo-v13.h)
 *   - Smart active/last-booted OS version (Ps5ActiveOsVer, fallback v1.3)
 *   - Sleek 5px rounded progress bar + floating bottom key hints
 */
#ifndef PS5_BOOT_SCREEN_H
#define PS5_BOOT_SCREEN_H
#include <Protocol/GraphicsOutput.h>
#include <Protocol/HiiFont.h>
#include "ps5-boot-logo-v13.h"

#define PS5_SCREEN_VERSION L"v1.3"

STATIC EFI_GUID mPs5HiiFontGuid = { 0xe9ca4775, 0x8657, 0x47fc, { 0x97, 0xe7, 0x7e, 0xd6, 0x5a, 0x08, 0x43, 0x24 } };

STATIC VOID Ps5ScreenFill(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINT8 R, UINT8 G, UINT8 B, UINTN X, UINTN Y, UINTN W, UINTN H) {
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL P;
  if (W == 0 || H == 0) return;
  P.Red = R; P.Green = G; P.Blue = B; P.Reserved = 0;
  Gop->Blt(Gop, &P, EfiBltVideoFill, 0, 0, X, Y, W, H, 0);
}

STATIC VOID Ps5ScreenRoundedRect(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINT8 R, UINT8 G, UINT8 B, UINTN X, UINTN Y, UINTN W, UINTN H, UINTN Rad) {
  if (W == 0 || H == 0) return;
  if (Rad * 2 > W) Rad = W / 2;
  if (Rad * 2 > H) Rad = H / 2;
  Ps5ScreenFill(Gop, R, G, B, X, Y + Rad, W, H - 2 * Rad);
  INTN Rd = (INTN)Rad;
  INTN R2 = Rd * Rd;
  for (INTN Dy = 0; Dy < Rd; Dy++) {
    INTN DistY = Rd - Dy;
    INTN Dx = 0;
    while ((Dx + 1) * (Dx + 1) + DistY * DistY <= R2) Dx++;
    UINTN Inset = (UINTN)(Rd - Dx);
    Ps5ScreenFill(Gop, R, G, B, X + Inset, Y + (UINTN)Dy, W - 2 * Inset, 1);
    Ps5ScreenFill(Gop, R, G, B, X + Inset, Y + H - 1 - (UINTN)Dy, W - 2 * Inset, 1);
  }
}

/* Fast integer dual-radial ambient blush pixel color at (X, Y) on a W x H monitor (no FPU needed!) */
STATIC VOID Ps5BlushColor(UINTN X, UINTN Y, UINTN W, UINTN H, UINT8 *OutR, UINT8 *OutG, UINT8 *OutB) {
  /* Primary centered PSWloader Blue aura */
  INT64 Cx1 = (INT64)(W / 2), Cy1 = (INT64)((H * 46) / 100);
  INT64 Rx1 = (INT64)((W * 42) / 100), Ry1 = (INT64)((H * 48) / 100);
  if (Rx1 < 1) Rx1 = 1;
  if (Ry1 < 1) Ry1 = 1;
  INT64 Dx1 = ((INT64)X - Cx1) * 256 / Rx1;
  INT64 Dy1 = ((INT64)Y - Cy1) * 256 / Ry1;
  INT64 D1  = (Dx1 * Dx1 + Dy1 * Dy1) >> 8; /* 0..256 = inside radius */
  UINT64 G1 = 0;
  if (D1 < 256) {
    UINT64 Inv = (UINT64)(256 - D1);
    G1 = (Inv * Inv * Inv) >> 16; /* cubic smooth falloff 0..256 */
  }
  /* Secondary subtle indigo blush upper-right */
  INT64 Cx2 = (INT64)((W * 66) / 100), Cy2 = (INT64)((H * 34) / 100);
  INT64 Rx2 = (INT64)((W * 45) / 100), Ry2 = (INT64)((H * 50) / 100);
  if (Rx2 < 1) Rx2 = 1;
  if (Ry2 < 1) Ry2 = 1;
  INT64 Dx2 = ((INT64)X - Cx2) * 256 / Rx2;
  INT64 Dy2 = ((INT64)Y - Cy2) * 256 / Ry2;
  INT64 D2  = (Dx2 * Dx2 + Dy2 * Dy2) >> 8;
  UINT64 G2 = 0;
  if (D2 < 256) {
    UINT64 Inv2 = (UINT64)(256 - D2);
    G2 = (Inv2 * Inv2 * Inv2) >> 16;
  }
  UINT64 R = 0x0B + ((G1 * 12 + G2 * 10) >> 8);
  UINT64 G = 0x0D + ((G1 * 26 + G2 * 16) >> 8);
  UINT64 B = 0x12 + ((G1 * 56 + G2 * 42) >> 8);
  *OutR = (UINT8)(R > 255 ? 255 : R);
  *OutG = (UINT8)(G > 255 ? 255 : G);
  *OutB = (UINT8)(B > 255 ? 255 : B);
}

/* Render fullscreen ambient blush row-by-row in a single GOP Blt buffer (zero banding, zero box!) */
STATIC VOID Ps5DrawFullscreenBlush(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN W, UINTN H) {
  /* Render in 4-pixel-tall strips to keep allocation tiny (< 64 KB even at 4K) while looking completely smooth */
  UINTN StripH = 4;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Row = AllocatePool(W * StripH * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Row == NULL) {
    Ps5ScreenFill(Gop, 0x0D, 0x10, 0x16, 0, 0, W, H);
    return;
  }
  for (UINTN Y = 0; Y < H; Y += StripH) {
    UINTN Ch = (Y + StripH <= H) ? StripH : (H - Y);
    for (UINTN Sy = 0; Sy < Ch; Sy++) {
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Dst = &Row[Sy * W];
      for (UINTN X = 0; X < W; X += 4) {
        UINT8 R, G, B;
        Ps5BlushColor(X, Y + Sy, W, H, &R, &G, &B);
        UINTN End = (X + 4 <= W) ? (X + 4) : W;
        for (UINTN K = X; K < End; K++) {
          Dst[K].Red = R; Dst[K].Green = G; Dst[K].Blue = B; Dst[K].Reserved = 0;
        }
      }
    }
    Gop->Blt(Gop, Row, EfiBltBufferToVideo, 0, 0, 0, Y, W, Ch, 0);
  }
  FreePool(Row);
}

/* Decode RGBA RLE brand lockup and alpha-blend seamlessly onto the exact radial blush background */
STATIC VOID Ps5ScreenBlitLogoBlush(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Lx, UINTN Ly, UINTN W, UINTN H) {
  UINTN Total = PS5_LOGO_W * PS5_LOGO_H;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Buf = AllocatePool(Total * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (Buf == NULL) return;
  UINTN Out = 0;
  for (UINTN I = 0; I + 4 < PS5_LOGO_RLE_LEN && Out < Total; I += 5) {
    UINT8 Cnt = mPs5LogoRle[I];
    UINT8 Sr = mPs5LogoRle[I + 1], Sg = mPs5LogoRle[I + 2], Sb = mPs5LogoRle[I + 3], Sa = mPs5LogoRle[I + 4];
    for (UINT8 K = 0; K < Cnt && Out < Total; K++) {
      UINTN Px = Lx + (Out % PS5_LOGO_W);
      UINTN Py = Ly + (Out / PS5_LOGO_W);
      if (Sa == 255) {
        Buf[Out].Red = Sr; Buf[Out].Green = Sg; Buf[Out].Blue = Sb; Buf[Out].Reserved = 0;
      } else {
        UINT8 Br, Bg, Bb;
        Ps5BlushColor(Px, Py, W, H, &Br, &Bg, &Bb);
        if (Sa == 0) {
          Buf[Out].Red = Br; Buf[Out].Green = Bg; Buf[Out].Blue = Bb; Buf[Out].Reserved = 0;
        } else {
          UINTN Inv = 255 - Sa;
          Buf[Out].Red   = (UINT8)((Sr * Sa + Br * Inv) / 255);
          Buf[Out].Green = (UINT8)((Sg * Sa + Bg * Inv) / 255);
          Buf[Out].Blue  = (UINT8)((Sb * Sa + Bb * Inv) / 255);
          Buf[Out].Reserved = 0;
        }
      }
      Out++;
    }
  }
  Gop->Blt(Gop, Buf, EfiBltBufferToVideo, 0, 0, Lx, Ly, PS5_LOGO_W, PS5_LOGO_H, 0);
  FreePool(Buf);
}

STATIC UINTN Ps5ScreenTextWidth(CONST CHAR16 *Text, UINTN Scale) {
  UINTN N = 0;
  while (Text[N] != 0) N++;
  return N * EFI_GLYPH_WIDTH * Scale;
}

STATIC VOID Ps5ScreenText(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_HII_FONT_PROTOCOL *Font, CONST CHAR16 *Text,
                          UINTN X, UINTN Y, UINTN Scale, UINT8 R, UINT8 G, UINT8 B) {
  for (UINTN C = 0; Text[C] != 0; C++) {
    EFI_IMAGE_OUTPUT *Blt = NULL;
    UINTN Baseline = 0;
    if (EFI_ERROR(Font->GetGlyph(Font, Text[C], NULL, &Blt, &Baseline)) || Blt == NULL) continue;
    if (Blt->Image.Bitmap != NULL) {
      for (UINTN Py = 0; Py < Blt->Height; Py++) {
        for (UINTN Px = 0; Px < Blt->Width; Px++) {
          EFI_GRAPHICS_OUTPUT_BLT_PIXEL *S = &Blt->Image.Bitmap[Py * Blt->Width + Px];
          if ((UINTN)S->Red + S->Green + S->Blue > 3 * 128)
            Ps5ScreenFill(Gop, R, G, B, X + (C * EFI_GLYPH_WIDTH + Px) * Scale, Y + Py * Scale, Scale, Scale);
        }
      }
      FreePool(Blt->Image.Bitmap);
    }
    FreePool(Blt);
  }
}

STATIC UINTN mPs5ScreenBarX, mPs5ScreenBarY, mPs5ScreenBarW, mPs5ScreenBarH, mPs5ScreenLastBarW;

STATIC BOOLEAN Ps5BootScreenDraw(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, BOOLEAN German) {
  EFI_HII_FONT_PROTOCOL *Font = NULL;
  UINTN W, H;
  CONST CHAR16 *Keys = German ? L"ESC: UEFI-BIOS   \x00b7   ENTF: Bootmen\x00fc" : L"ESC: UEFI BIOS   \x00b7   DEL: Boot Menu";
  if (Gop == NULL || Gop->Mode == NULL || Gop->Mode->Info == NULL) return FALSE;
  W = Gop->Mode->Info->HorizontalResolution;
  H = Gop->Mode->Info->VerticalResolution;
  if (W < 640 || H < 400) return FALSE;
  if (gST->ConOut != NULL) { gST->ConOut->EnableCursor(gST->ConOut, FALSE); gST->ConOut->ClearScreen(gST->ConOut); }

  /* 1. Fullscreen ambient blush background (zero window, adapts to any monitor aspect ratio) */
  Ps5DrawFullscreenBlush(Gop, W, H);

  /* 2. Centered alpha-blended 4x-SSAA PSWloader Logo + Wordmark */
  UINTN Ly = (H * 44) / 100;
  if (Ly > PS5_LOGO_H / 2) Ly -= PS5_LOGO_H / 2;
  if (W >= PS5_LOGO_W + 32) {
    Ps5ScreenBlitLogoBlush(Gop, (W - PS5_LOGO_W) / 2, Ly, W, H);
  }

  /* 3. Smart active/last-booted OS version + floating bottom key hints */
  if (!EFI_ERROR(gBS->LocateProtocol(&mPs5HiiFontGuid, NULL, (VOID **)&Font)) && Font != NULL) {
    CHAR16 VerBuf[32];
    CHAR8  VerAsc[24];
    UINTN  VerSz = sizeof(VerAsc) - 1;
    CONST CHAR16 *VerStr = PS5_SCREEN_VERSION;
    if (!EFI_ERROR(gRT->GetVariable(L"Ps5ActiveOsVer", &gEfiGlobalVariableGuid, NULL, &VerSz, VerAsc)) && VerSz > 0) {
      VerAsc[VerSz] = 0;
      UINTN Vi = 0;
      for (; Vi < VerSz && Vi < 30 && VerAsc[Vi] >= 0x20 && VerAsc[Vi] < 0x7F; Vi++) VerBuf[Vi] = (CHAR16)VerAsc[Vi];
      VerBuf[Vi] = 0;
      if (Vi > 0) VerStr = VerBuf;
    }
    UINTN VerScale = (H >= 1080) ? 2 : 1;
    UINTN WVer = Ps5ScreenTextWidth(VerStr, VerScale);
    Ps5ScreenText(Gop, Font, VerStr, (W - WVer) / 2, Ly + PS5_LOGO_H + 8, VerScale, 0xB6, 0xC2, 0xD4);

    UINTN HintScale = (H >= 1080) ? 2 : 1;
    UINTN WKeys = Ps5ScreenTextWidth(Keys, HintScale);
    Ps5ScreenText(Gop, Font, Keys, (W > WKeys ? (W - WKeys) / 2 : 0), H - 72, HintScale, 0xD4, 0xDC, 0xE8);
  }

  /* 4. Sleek floating 5px rounded progress bar */
  mPs5ScreenBarW = (W >= 1200) ? 380 : (W / 3);
  mPs5ScreenBarX = (W - mPs5ScreenBarW) / 2;
  mPs5ScreenBarY = Ly + PS5_LOGO_H + ((H >= 1440) ? 74 : 56);
  mPs5ScreenBarH = 5;
  mPs5ScreenLastBarW = 0;
  Ps5ScreenRoundedRect(Gop, 0x1F, 0x28, 0x38, mPs5ScreenBarX, mPs5ScreenBarY, mPs5ScreenBarW, mPs5ScreenBarH, 2);
  return TRUE;
}

STATIC VOID Ps5BootScreenProgress(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Permille) {
  if (Gop == NULL || mPs5ScreenBarW == 0) return;
  if (Permille > 1000) Permille = 1000;
  UINTN WFill = mPs5ScreenBarW * Permille / 1000;
  if (WFill == mPs5ScreenLastBarW) return;
  mPs5ScreenLastBarW = WFill;
  if (WFill >= 5) {
    Ps5ScreenRoundedRect(Gop, 0x3A, 0x86, 0xE0, mPs5ScreenBarX, mPs5ScreenBarY, WFill, mPs5ScreenBarH, 2);
  } else if (WFill > 0) {
    Ps5ScreenFill(Gop, 0x3A, 0x86, 0xE0, mPs5ScreenBarX, mPs5ScreenBarY, WFill, mPs5ScreenBarH);
  }
}
#endif
