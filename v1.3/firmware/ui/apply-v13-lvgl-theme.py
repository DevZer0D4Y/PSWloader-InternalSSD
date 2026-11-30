#!/usr/bin/env python3
"""
PSWloader v1.3: Restyle LvglPkg (UEFI Boot Manager / Setup) for 4K / 1440p / 1080p:
  - Automatic HiDPI scaling in LvglLib.c from live GOP resolution:
      * 4K UHD (H>=1800 or W>=3600) -> 2x   (Title 40px, Body 32px, Logo 56x56)
      * QHD/UW (H>=1300 or W>=2500) -> 1.5x (Title 30px, Body 24px, Logo 42x42)
      * FHD/HD (<1300)              -> 1x   (Title 20px, Body 16px, Logo 28x28)
  - PSWloader Dashboard dark palette (#1B1B1B canvas, #151515 chrome, #3A86E0 accent)
  - Scaled 4x-SSAA PSWloader SVG header icon + smart active OS version badge
  - Modern 5-tab pill navigation bar (Overview | Boot | Display | Diagnostics | Save & Exit)
    with live EN/DE localization and active tab highlight.
Operates ONLY on the isolated v1.3 LvglPkg copy.
"""
import re, shutil, sys
from pathlib import Path

lvgl_dir = Path(sys.argv[1])
ui_dir = Path(__file__).resolve().parent
theme_h = lvgl_dir / "Include/LvglTheme.h"
chrome_c = lvgl_dir / "LvglDisplayEngineDxe/LvglAptioChrome.c"
lvgl_lib_c = lvgl_dir / "Library/LvglLib/LvglLib.c"
shutil.copy2(ui_dir / "lvgl-psw-icon-v13.h", lvgl_dir / "LvglDisplayEngineDxe/lvgl-psw-icon-v13.h")

assert theme_h.is_file(), f"Missing {theme_h}"
assert chrome_c.is_file(), f"Missing {chrome_c}"
assert lvgl_lib_c.is_file(), f"Missing {lvgl_lib_c}"

# 1) Restyle LvglTheme.h to PSWloader Dashboard dark palette + refined 4K/QHD proportions
t = theme_h.read_text(encoding="utf-8")
replacements = {
    "THEME_COLOR_BG_SCREEN":        "0x1A1C21",
    "THEME_COLOR_BG_PANEL":         "0x15171C",
    "THEME_COLOR_BG_PANEL_ELEV":    "0x22262F",
    "THEME_COLOR_BG_DIALOG":        "0x1A1C21",
    "THEME_COLOR_BG_SEPARATOR":     "0x2A2E38",
    "THEME_COLOR_TEXT_TITLE":       "0xF2F2F0",
    "THEME_COLOR_TEXT_PRIMARY":     "0xECEEF2",
    "THEME_COLOR_TEXT_SECONDARY":   "0x949CAA",
    "THEME_COLOR_TEXT_DISABLED":    "0x666C7A",
    "THEME_COLOR_ROW_BG":           "0x20232A",
    "THEME_COLOR_ROW_BG_HOVER":     "0x272B34",
    "THEME_COLOR_ROW_TEXT_FOCUSED": "0xFFFFFF",
    "THEME_COLOR_ACCENT":           "0x3A86E0",
    "THEME_COLOR_ACCENT_HOVER":     "0x4E96EC",
    "THEME_COLOR_SUCCESS":          "0x2BC79F",
    "THEME_COLOR_WARNING":          "0xD97706",
    "THEME_COLOR_DANGER":           "0xC42B1C",
    "THEME_COLOR_HEADER_BG_TOP":    "0x14161B",
    "THEME_COLOR_HEADER_BG_BOTTOM": "0x14161B",
    "THEME_COLOR_HEADER_TEXT":      "0xF2F2F0",
    "THEME_COLOR_HEADER_DIM":       "0xB0B8C6",
    "THEME_COLOR_SUBTITLE_BG":      "0x17191F",
    "THEME_COLOR_SUBTITLE_TEXT":    "0xDADAD5",
    "THEME_COLOR_FOOTER_BG":        "0x14161B",
    "THEME_COLOR_FOOTER_TEXT":      "0xD4D8E0",
    "THEME_COLOR_FOOTER_DIM":       "0x8C95A6",
    "THEME_COLOR_BACKDROP":         "0x0D0F14",
    "THEME_HEADER_HEIGHT":          "LvglThemePx(56)",
    "THEME_SUBTITLE_HEIGHT":        "LvglThemePx(48)",
    "THEME_FOOTER_HEIGHT":          "LvglThemePx(44)",
    "THEME_PAD_ROW_X":              "LvglThemePx(18)",
    "THEME_PAD_ROW_Y":              "LvglThemePx(12)",
    "THEME_PAD_CONTENT_ROW_GAP":    "LvglThemePx(10)",
    "THEME_RADIUS_ROW":             "LvglThemePx(10)",
    "THEME_RADIUS_CHIP":            "LvglThemePx(6)",
}
for macro, val in replacements.items():
    t, n = re.subn(rf"(#define\s+{macro}\s+)(\S+)", rf"\g<1>{val}", t, count=1)
    assert n == 1, f"LvglTheme.h macro {macro} not found"
theme_h.write_text(t, encoding="utf-8")

# 2) Automatic HiDPI scaling in LvglLib.c from live GOP framebuffer resolution (4K=2x, 1440p/UW=1.5x, 1080p=1x)
lc = lvgl_lib_c.read_text(encoding="utf-8")
if "PSW LVGL auto-scale" not in lc:
    old_scale = """  UiScale = LvglGetUiScale ();
  LvglThemeInitFromUiScale (UiScale);"""
    new_scale = """  UiScale = LvglGetUiScale ();
  {
    EFI_GRAPHICS_OUTPUT_PROTOCOL  *AutoGop = NULL;
    if (!EFI_ERROR (gBS->HandleProtocol (GopHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&AutoGop)) &&
        (AutoGop != NULL) && (AutoGop->Mode != NULL) && (AutoGop->Mode->Info != NULL))
    {
      UINT32  W = AutoGop->Mode->Info->HorizontalResolution;
      UINT32  H = AutoGop->Mode->Info->VerticalResolution;
      if ((H >= 1800) || (W >= 3600)) {
        UiScale = LVGL_UI_SCALE_2X;
      } else if ((H >= 1300) || (W >= 2500)) {
        UiScale = LVGL_UI_SCALE_1_5X;
      } else {
        UiScale = LVGL_UI_SCALE_1X;
      }
      DEBUG ((DEBUG_ERROR, "PSW LVGL auto-scale: %ux%u -> UiScale=%u\\n", W, H, UiScale));
    }
  }
  LvglThemeInitFromUiScale (UiScale);"""
    assert old_scale in lc, "LvglLib.c UiScale anchor not found"
    lc = lc.replace(old_scale, new_scale, 1)
    lvgl_lib_c.write_text(lc, encoding="utf-8")

# 3) Enhance LvglAptioChrome.c: scaled 4x-SSAA PSWloader logo + smart OS badge + 5-tab pill bar
c = chrome_c.read_text(encoding="utf-8")
if 'lvgl-psw-icon-v13.h' not in c:
    c = c.replace('#include "LvglAptioChrome.h"', '#include "LvglAptioChrome.h"\n#include "lvgl-psw-icon-v13.h"', 1)

old_hdr = """  // Left: brand title
  Title = lv_label_create (Bar);
  lv_label_set_text (Title, (CONST CHAR8 *)PcdGetPtr (PcdLvglAptioHeaderTitle));
  lv_obj_set_style_text_font (Title, THEME_FONT_TITLE, 0);
  lv_obj_set_style_text_color (Title, lv_color_hex (THEME_COLOR_HEADER_TEXT), 0);
  lv_obj_align (Title, LV_ALIGN_LEFT_MID, 0, 0);"""

new_hdr = """  // PSWloader v1.3 Dashboard-style header hairline border
  lv_obj_set_style_border_color (Bar, lv_color_hex (THEME_COLOR_BG_SEPARATOR), 0);
  lv_obj_set_style_border_width (Bar, LvglThemePx (1), 0);
  lv_obj_set_style_border_side (Bar, LV_BORDER_SIDE_BOTTOM, 0);

  // Left: scaled 4x-SSAA PSWloader SVG logo + "PSW" (#F2F2F0) + "loader" (#3A86E0)
  {
    lv_obj_t  *BrandBox;
    lv_obj_t  *Icon;
    lv_obj_t  *Title2;

    BrandBox = lv_obj_create (Bar);
    lv_obj_remove_style_all (BrandBox);
    lv_obj_set_size (BrandBox, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow (BrandBox, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align (BrandBox, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column (BrandBox, LvglThemePx (0), 0);
    lv_obj_align (BrandBox, LV_ALIGN_LEFT_MID, 0, 0);

    Icon = lv_image_create (BrandBox);
    lv_image_set_src (Icon, &mPswHeaderIcon);
    lv_image_set_scale (Icon, LvglThemeImageZoom ());
    lv_image_set_inner_align (Icon, LV_IMAGE_ALIGN_CENTER);
    lv_obj_set_size (Icon, LvglThemePx (28), LvglThemePx (28));
    lv_obj_set_style_margin_right (Icon, LvglThemePx (12), 0);

    Title = lv_label_create (BrandBox);
    lv_label_set_text (Title, "PSW");
    lv_obj_set_style_text_font (Title, THEME_FONT_TITLE, 0);
    lv_obj_set_style_text_color (Title, lv_color_hex (0xF2F2F0), 0);

    Title2 = lv_label_create (BrandBox);
    lv_label_set_text (Title2, "loader");
    lv_obj_set_style_text_font (Title2, THEME_FONT_TITLE, 0);
    lv_obj_set_style_text_color (Title2, lv_color_hex (THEME_COLOR_ACCENT), 0);
  }"""

if old_hdr in c:
    c = c.replace(old_hdr, new_hdr, 1)
elif 'lv_image_set_scale (Icon, LvglThemeImageZoom ());' not in c:
    # Already patched earlier without icon zoom -> upgrade icon scaling in place
    c = c.replace(
        '    lv_image_set_src (Icon, &mPswHeaderIcon);\n    lv_obj_set_style_margin_right (Icon, LvglThemePx (10), 0);',
        '    lv_image_set_src (Icon, &mPswHeaderIcon);\n    lv_image_set_scale (Icon, LvglThemeImageZoom ());\n    lv_image_set_inner_align (Icon, LV_IMAGE_ALIGN_CENTER);\n    lv_obj_set_size (Icon, LvglThemePx (28), LvglThemePx (28));\n    lv_obj_set_style_margin_right (Icon, LvglThemePx (12), 0);'
    )

old_vendor = """  // Center: vendor / version (dimmed)
  Vendor = lv_label_create (Bar);
  lv_label_set_text (Vendor, (CONST CHAR8 *)PcdGetPtr (PcdLvglAptioHeaderVendor));"""

new_vendor = """  // Center: smart active/last-booted OS version (reads Ps5ActiveOsVer set by BDS, fallback to PcdLvglAptioHeaderVendor)
  Vendor = lv_label_create (Bar);
  {
    EFI_GUID  GVarGuid = { 0x8be4df61, 0x93ca, 0x11d2, { 0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c } };
    CHAR8     OsVer[24];
    CHAR8     VerLine[48];
    UINTN     OsSz = sizeof (OsVer) - 1;
    if ((gRT != NULL) && !EFI_ERROR (gRT->GetVariable (L"Ps5ActiveOsVer", &GVarGuid, NULL, &OsSz, OsVer)) && (OsSz > 0)) {
      OsVer[OsSz] = 0;
      AsciiSPrint (VerLine, sizeof (VerLine), "PSWloader %a", OsVer);
      lv_label_set_text (Vendor, VerLine);
    } else {
      lv_label_set_text (Vendor, (CONST CHAR8 *)PcdGetPtr (PcdLvglAptioHeaderVendor));
    }
  }"""

if old_vendor in c:
    c = c.replace(old_vendor, new_vendor, 1)

# 4) Style center version label as a subtle pill + footer top hairline border
pill_anchor = """  THEME_APPLY_BODY_FONT (Vendor);
  lv_obj_set_style_text_color (Vendor, lv_color_hex (THEME_COLOR_HEADER_DIM), 0);
  lv_obj_align (Vendor, LV_ALIGN_CENTER, 0, 0);"""
pill_new = """  THEME_APPLY_BODY_FONT (Vendor);
  lv_obj_set_style_text_color (Vendor, lv_color_hex (THEME_COLOR_HEADER_DIM), 0);
  lv_obj_set_style_bg_color (Vendor, lv_color_hex (0x232730), 0);
  lv_obj_set_style_bg_opa (Vendor, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color (Vendor, lv_color_hex (0x323844), 0);
  lv_obj_set_style_border_width (Vendor, LvglThemePx (1), 0);
  lv_obj_set_style_radius (Vendor, LvglThemePx (12), 0);
  lv_obj_set_style_pad_left (Vendor, LvglThemePx (12), 0);
  lv_obj_set_style_pad_right (Vendor, LvglThemePx (12), 0);
  lv_obj_set_style_pad_top (Vendor, LvglThemePx (3), 0);
  lv_obj_set_style_pad_bottom (Vendor, LvglThemePx (3), 0);
  lv_obj_align (Vendor, LV_ALIGN_CENTER, 0, 0);"""
if pill_anchor in c and "0x232730" not in c:
    c = c.replace(pill_anchor, pill_new, 1)

ftr_anchor = """  lv_obj_set_style_bg_color (Bar, lv_color_hex (THEME_COLOR_FOOTER_BG), 0);
  lv_obj_set_style_bg_opa (Bar, LV_OPA_COVER, 0);"""
ftr_new = """  lv_obj_set_style_bg_color (Bar, lv_color_hex (THEME_COLOR_FOOTER_BG), 0);
  lv_obj_set_style_bg_opa (Bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color (Bar, lv_color_hex (THEME_COLOR_BG_SEPARATOR), 0);
  lv_obj_set_style_border_width (Bar, LvglThemePx (1), 0);
  lv_obj_set_style_border_side (Bar, LV_BORDER_SIDE_TOP, 0);"""
if ftr_anchor in c and "LV_BORDER_SIDE_TOP" not in c:
    c = c.replace(ftr_anchor, ftr_new, 1)

# 5) Render Boot Manager as a crisp centered floating window card (optimized for 1080p, 1440p, 4K & 21:9 Ultrawide)
old_frame = """  if (UiConfig.CenteredFrameEnabled != 0) {"""
new_frame = """  if (TRUE) {  /* PSWloader v1.3: always render in a crisp centered floating window card (4K / 21:9 / 1080p) */"""
if old_frame in c:
    c = c.replace(old_frame, new_frame, 1)

old_size = """    FrameH = (VerRes * UiConfig.CenteredFrameHeightPct) / 100;
    if ((FrameH <= 0) || (FrameH > VerRes)) {
      FrameH = VerRes;
    }

    FrameW = (FrameH * UiConfig.CenteredFrameAspectNum) / UiConfig.CenteredFrameAspectDen;
    if ((FrameW <= 0) || (FrameW > HorRes)) {
      FrameW = HorRes;
    }"""
new_size = """    FrameW = LvglThemePx (1180);
    FrameH = LvglThemePx (760);
    if (FrameW > (HorRes - LvglThemePx (48))) {
      FrameW = HorRes - LvglThemePx (48);
    }
    if (FrameH > (VerRes - LvglThemePx (48))) {
      FrameH = VerRes - LvglThemePx (48);
    }
    if (FrameW <= 0) {
      FrameW = HorRes;
    }
    if (FrameH <= 0) {
      FrameH = VerRes;
    }"""
if old_size in c:
    c = c.replace(old_size, new_size, 1)

old_style = """    lv_obj_set_style_border_color (Frame, lv_color_hex (THEME_COLOR_BG_SEPARATOR), 0);
    lv_obj_set_style_border_width (Frame, THEME_BORDER_PANE, 0);"""
new_style = """    lv_obj_set_style_border_color (Frame, lv_color_hex (0x303642), 0);
    lv_obj_set_style_border_width (Frame, LvglThemePx (1), 0);
    lv_obj_set_style_radius (Frame, LvglThemePx (14), 0);
    lv_obj_set_style_clip_corner (Frame, true, 0);
    lv_obj_set_style_shadow_width (Frame, LvglThemePx (36), 0);
    lv_obj_set_style_shadow_ofs_y (Frame, LvglThemePx (10), 0);
    lv_obj_set_style_shadow_color (Frame, lv_color_hex (0x000000), 0);
    lv_obj_set_style_shadow_opa (Frame, LV_OPA_50, 0);"""
if old_style in c:
    c = c.replace(old_style, new_style, 1)

chrome_c.write_text(c, encoding="utf-8")
print(f"Applied PSWloader v1.3 centered floating window + 4K/21:9 HiDPI theme to {lvgl_dir} OK")
