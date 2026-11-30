#!/usr/bin/env python3
"""make-led-sphere.py v1.1 - the colour sphere of the Dashboard's console light "Mix" (a fifth button that
opens a sphere with all three colours to mix them; v1.1: colour wheel without hard edges). Prints the base64 PNG for $LedSpherePng in
PSWDashboard.ps1. A colour wheel: blue at the top, orange bottom right, white bottom left (formula below = Get-LedMixAt in the
Dashboard); colour = what the three LEDs look like together (blue + orange = purple/pink), lightly shaded as a sphere."""
import base64, io, math
from PIL import Image
S = 180; R = S / 2
# v1.1: a colour wheel instead of the triangle (no hard edges): the angle is the hue - blue at the top, orange at the bottom
# right, white at the bottom left, between two poles a cross-fade (half way = both at 100 %, e.g. ice blue); the distance from
# the centre is the saturation - towards the centre the third channel comes in, (1 - r)^2 (centre = all three at 100 %).
# Same formula as Get-LedMixAt / Get-LedMixPoint in the Dashboard. Order around the wheel (clockwise): blue, orange, white.
ORDER = [0, 2, 1]   # channel at -90, 30, 150 degrees (blue, orange, white)
def mix_at(x, y):
    r = min(1.0, math.hypot(x, y) / R)
    a = (math.degrees(math.atan2(y, x)) + 90.0) % 360.0      # 0 = top, clockwise
    seg = int(a // 120.0) % 3; tt = (a - 120.0 * seg) / 120.0
    rim = [0.0, 0.0, 0.0]
    rim[ORDER[seg]] = min(1.0, 2.0 * (1.0 - tt)); rim[ORDER[(seg + 1) % 3]] = min(1.0, 2.0 * tt)
    c = (1.0 - r) ** 2                                         # the third channel comes in quadratically towards the centre
    return [v + (1.0 - v) * c for v in rim]
# what the LED really mixes - blue + orange is purple/pink (PS5 Linux presets: blue 0x40 + orange 0xff "purple", blue 0x20 +
# orange 0xff "pink_violet", white 0x30 + orange 0xff "salmon_pink"); perceived strength of a channel = share ** 0.6 * gain
LED = [(40, 90, 255), (255, 248, 240), (255, 80, 0)]
GAIN = [1.0, 0.7, 0.6]
def colour(m):
    c = [sum((m[i] ** 0.6) * GAIN[i] * LED[i][k] for i in range(3)) for k in range(3)]
    s = 255 / max(c); return [v * s for v in c]
img = Image.new('RGB', (S * 2, S * 2)); px = img.load()
for j in range(S * 2):
    for i in range(S * 2):
        x = (i + 0.5) / 2 - R; y = (j + 0.5) / 2 - R; r = math.hypot(x, y) / R
        if r > 1.0: px[i, j] = (36, 36, 36); continue
        c = colour(mix_at(x, y))
        z = math.sqrt(max(0.0, 1 - r * r)); shade = 0.72 + 0.28 * z
        hl = max(0.0, 1 - math.hypot(x + R * 0.35, y + R * 0.4) / (R * 0.55)) ** 2 * 0.22   # soft highlight top left
        px[i, j] = tuple(int(min(255, v * shade + (255 - v * shade) * hl)) for v in c)
img = img.resize((S, S), Image.LANCZOS)
b = io.BytesIO(); img.save(b, 'PNG', optimize=True); print(base64.b64encode(b.getvalue()).decode())
