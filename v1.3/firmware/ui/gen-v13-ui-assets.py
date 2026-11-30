#!/usr/bin/env python3
"""
PSWloader v1.3: Generate pixel-perfect 4x-SSAA UI assets for:
  1. Fullscreen ambient-blush Bootscreen (ps5-boot-logo-v13.h, RGBA RLE so it
     alpha-blends seamlessly over the radial PSWloader Blue ambient glow on ANY monitor!)
  2. LVGL v9 UEFI Boot Manager header icon (lvgl-psw-icon-v13.h, 28x28 ARGB8888)
  3. Optional 1920x1080 preview PNG for visual inspection.
"""
import math, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

OUT_DIR = Path(sys.argv[1])
PREVIEW = Path(sys.argv[2]) if len(sys.argv) > 2 else None

FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
FONT_REG  = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

def draw_round_seg(draw, x0, y0, x1, y1, width, color):
    r = width / 2.0
    dx, dy = x1 - x0, y1 - y0
    steps = max(2, int(math.hypot(dx, dy) * 2))
    for i in range(steps + 1):
        t = i / steps
        x = x0 + dx * t
        y = y0 + dy * t
        draw.ellipse((x - r, y - r, x + r, y + r), fill=color)

def render_psw_logo(size: int, cutout_rgba=(0x0E, 0x11, 0x17, 255)) -> Image.Image:
    """Exact PSWloader 30x30 SVG logo at `size`x`size` with 4x supersampling & transparent background."""
    ss = 4
    S = size * ss
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    pad = 0.5 * ss
    d.ellipse((pad, pad, S - pad, S - pad), fill=(0x3A, 0x86, 0xE0, 255))
    sc = S / 30.0
    w = 3.2 * sc
    for ox in (10.0, 16.0):
        x_l = ox * sc
        x_r = (ox + 5.5) * sc
        draw_round_seg(d, x_l, 9.0 * sc,  x_r, 15.0 * sc, w, cutout_rgba)
        draw_round_seg(d, x_r, 15.0 * sc, x_l, 21.0 * sc, w, cutout_rgba)
    return img.resize((size, size), Image.Resampling.LANCZOS)

def render_brand_lockup_rgba() -> Image.Image:
    """Render high-contrast transparent RGBA [Logo 76x76] + 'PSW' (#FFFFFF) + 'loader' (#55A8FF) with crisp drop shadow."""
    from PIL import ImageFilter
    logo = render_psw_logo(76, cutout_rgba=(0x0B, 0x0E, 0x14, 255))
    font = ImageFont.truetype(FONT_BOLD, 66)
    tmp = Image.new("RGBA", (720, 140), (0, 0, 0, 0))
    td = ImageDraw.Draw(tmp)
    b_a = td.textbbox((0, 0), "PSW", font=font)
    b_b = td.textbbox((0, 0), "loader", font=font)
    wa = b_a[2] - b_a[0]
    wb = b_b[2] - b_b[0]
    gap = 22
    pad = 14
    total_w = 76 + gap + wa + wb + pad * 2
    total_h = 88 + pad * 2
    fg = Image.new("RGBA", (total_w, total_h), (0, 0, 0, 0))
    fg.paste(logo, (pad, (total_h - 76) // 2), logo)
    d = ImageDraw.Draw(fg)
    ty = (total_h - (b_a[3] - b_a[1])) // 2 - b_a[1] - 1
    d.text((pad + 76 + gap - b_a[0], ty), "PSW", font=font, fill=(0xFF, 0xFF, 0xFF, 255))
    d.text((pad + 76 + gap + wa - b_b[0] + 1, ty), "loader", font=font, fill=(0x55, 0xA8, 0xFF, 255))
    # Soft dark drop shadow so the logo & wordmark pop cleanly off the ambient blush!
    alpha = fg.split()[3]
    sh = Image.new("RGBA", (total_w, total_h), (0x04, 0x06, 0x0A, 220))
    sh.putalpha(alpha.point(lambda a: int(a * 0.75)))
    sh = sh.filter(ImageFilter.GaussianBlur(radius=6))
    canvas = Image.new("RGBA", (total_w, total_h), (0, 0, 0, 0))
    canvas.paste(sh, (0, 4), sh)
    canvas.paste(fg, (0, 0), fg)
    return canvas

def write_rgba_rle_header(img: Image.Image, path: Path):
    """Encode RGBA image as compact RLE (count[1..255], R, G, B, A) for alpha-blended GOP Blt."""
    w, h = img.size
    px = list(img.getdata())
    rle = bytearray()
    i, n = 0, len(px)
    while i < n:
        c = px[i]
        # Quantize near-transparent pixels to exact 0 for ultra-compact RLE
        if c[3] < 4:
            c = (0, 0, 0, 0)
        run = 1
        while i + run < n and run < 255:
            nx = px[i + run]
            if nx[3] < 4:
                nx = (0, 0, 0, 0)
            if nx != c:
                break
            run += 1
        rle.extend((run, c[0], c[1], c[2], c[3]))
        i += run
    lines = [
        "/* Auto-generated PSWloader v1.3 4x-SSAA RGBA brand lockup (RLE) */",
        "#ifndef PS5_BOOT_LOGO_V13_H",
        "#define PS5_BOOT_LOGO_V13_H",
        f"#define PS5_LOGO_W {w}U",
        f"#define PS5_LOGO_H {h}U",
        f"#define PS5_LOGO_RLE_LEN {len(rle)}U",
        "STATIC CONST UINT8 mPs5LogoRle[] = {",
    ]
    for off in range(0, len(rle), 15):
        chunk = ", ".join(f"0x{b:02X}" for b in rle[off:off+15])
        lines.append(f"  {chunk},")
    lines.append("};")
    lines.append("#endif")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {path} ({w}x{h}, RGBA RLE {len(rle)} bytes)")

def write_lvgl_icon_header(path: Path, size: int = 28):
    icon = render_psw_logo(size, cutout_rgba=(0x15, 0x15, 0x15, 255))
    raw = bytearray()
    for r, g, b, a in icon.getdata():
        raw.extend((b, g, r, a))
    lines = [
        "/* Auto-generated PSWloader v1.3 exact 4x-SSAA SVG logo for LVGL v9 Boot Manager header */",
        "#ifndef LVGL_PSW_ICON_V13_H",
        "#define LVGL_PSW_ICON_V13_H",
        f"static const uint8_t mPswHeaderIconMap[{len(raw)}] = {{",
    ]
    for off in range(0, len(raw), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in raw[off:off+16])
        lines.append(f"  {chunk},")
    lines.append("};")
    lines.append("static const lv_image_dsc_t mPswHeaderIcon = {")
    lines.append("  .header = {")
    lines.append("    .magic = LV_IMAGE_HEADER_MAGIC,")
    lines.append("    .cf = LV_COLOR_FORMAT_ARGB8888,")
    lines.append("    .flags = 0,")
    lines.append(f"    .w = {size},")
    lines.append(f"    .h = {size},")
    lines.append(f"    .stride = {size * 4},")
    lines.append("  },")
    lines.append(f"  .data_size = {len(raw)},")
    lines.append("  .data = mPswHeaderIconMap,")
    lines.append("};")
    lines.append("#endif")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {path} ({size}x{size}, {len(raw)} bytes)")

def blush_pixel(x, y, W, H):
    """Deep moody obsidian #0B0D12 with subtle low-key ambient indigo/blue blush so the logo pops."""
    dx1 = (x - W * 0.50) / (W * 0.44)
    dy1 = (y - H * 0.46) / (H * 0.48)
    d1 = dx1 * dx1 + dy1 * dy1
    g1 = max(0.0, 1.0 - d1) ** 2.6 if d1 < 1.0 else 0.0
    dx2 = (x - W * 0.68) / (W * 0.45)
    dy2 = (y - H * 0.30) / (H * 0.50)
    d2 = dx2 * dx2 + dy2 * dy2
    g2 = max(0.0, 1.0 - d2) ** 2.8 if d2 < 1.0 else 0.0
    r = int(min(255, 0x0B + g1 * 12 + g2 * 10))
    g = int(min(255, 0x0D + g1 * 26 + g2 * 16))
    b = int(min(255, 0x12 + g1 * 56 + g2 * 42))
    return (r, g, b)

OUT_DIR.mkdir(parents=True, exist_ok=True)
lockup = render_brand_lockup_rgba()
write_rgba_rle_header(lockup, OUT_DIR / "ps5-boot-logo-v13.h")
write_lvgl_icon_header(OUT_DIR / "lvgl-psw-icon-v13.h", size=28)

if PREVIEW:
    W, H = 1920, 1080
    # Compute smooth fullscreen ambient blush at 1/4 res and upscale smoothly (matches GOP block render!)
    gw, gh = 240, 135
    gimg = Image.new("RGB", (gw, gh))
    gpx = gimg.load()
    for yy in range(gh):
        for xx in range(gw):
            gpx[xx, yy] = blush_pixel(xx * 8, yy * 8, W, H)
    img = gimg.resize((W, H), Image.Resampling.BILINEAR)
    # Alpha-composite crisp brand lockup right in the center
    lx = (W - lockup.width) // 2
    ly = int(H * 0.44) - lockup.height // 2
    img.paste(lockup, (lx, ly), lockup)
    d = ImageDraw.Draw(img)
    f_ver = ImageFont.truetype(FONT_REG, 24)
    f_key = ImageFont.truetype(FONT_REG, 24)
    d.text((W // 2, ly + lockup.height + 16), "v1.3", font=f_ver, fill=(0xB6, 0xC2, 0xD4), anchor="mm")
    bw, bh = 380, 5
    bx, by = (W - bw) // 2, ly + lockup.height + 54
    d.rounded_rectangle((bx, by, bx + bw, by + bh), radius=3, fill=(0x1F, 0x28, 0x38))
    d.rounded_rectangle((bx, by, bx + int(bw * 0.65), by + bh), radius=3, fill=(0x4D, 0xA3, 0xFF))
    d.text((W // 2, H - 64), "ESC: UEFI BIOS   ·   DEL: Boot Menu", font=f_key, fill=(0xD4, 0xDC, 0xE8), anchor="mm")
    img.save(PREVIEW)
    print(f"Saved fullscreen blush preview to {PREVIEW}")
