# Рисует команды меню (JSON из menu_check) через PIL: предпросмотр композиции, НЕ скриншот с устройства.
import json, sys, os, glob
import numpy as np
from PIL import Image, ImageDraw, ImageFont
FONT = None
for p in ['/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', '/usr/share/fonts/dejavu/DejaVuSans.ttf']:
    if os.path.exists(p): FONT = p
def font(sz): return ImageFont.truetype(FONT, max(6, int(round(sz))))
def backdrop(W, H):   # условный фон вместо 3D-сцены: тёмный жёлтый коридор
    y, x = np.mgrid[0:H, 0:W]; base = np.zeros((H, W, 3), np.float32)
    base[..., 0] = 120 + 20 * np.sin(x / 90.0); base[..., 1] = 104 + 16 * np.sin(x / 90.0); base[..., 2] = 52
    base *= (0.55 + 0.45 * (1 - np.abs(y / H - 0.5) * 1.4))[..., None]
    return Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), 'RGB')
def render(cmds, W, H, out):
    img = backdrop(W, H); d = ImageDraw.Draw(img, 'RGBA')
    def grad(c, x, y, w, h, vertical):
        x0, y0, x1, y1 = max(0, x), max(0, y), min(W, x + w), min(H, y + h)
        if x1 <= x0 or y1 <= y0: return
        reg = np.asarray(img.crop((x0, y0, x1, y1))).astype(np.float32)
        n = (y1 - y0) if vertical else (x1 - x0); t = (np.arange(n) + (y0 - y if vertical else x0 - x)) / max(1, (h if vertical else w) - 1); t = np.clip(t, 0, 1)
        a = np.array(c['c'], np.float32); b = np.array(c['d'], np.float32); col = a[None, :] * (1 - t[:, None]) + b[None, :] * t[:, None]
        col = col[:, None, :] if vertical else col[None, :, :]
        alpha = col[..., 3:4] / 255.0; reg = reg * (1 - alpha) + col[..., :3] * alpha
        img.paste(Image.fromarray(np.clip(reg, 0, 255).astype(np.uint8)), (x0, y0))
    for c in cmds:
        t = c['t']; col = tuple(c.get('c', [0, 0, 0, 255]))
        if t == 'rect': d.rectangle([c['x'], c['y'], c['x'] + c['w'] - 1, c['y'] + c['h'] - 1], fill=col)
        elif t == 'gv': grad(c, c['x'], c['y'], c['w'], c['h'], True)
        elif t == 'gh': grad(c, c['x'], c['y'], c['w'], c['h'], False)
        elif t == 'rr': d.rounded_rectangle([c['x'], c['y'], c['x'] + c['w'], c['y'] + c['h']], radius=c['k'] * min(c['w'], c['h']) / 2, fill=col)
        elif t == 'rrl': d.rounded_rectangle([c['x'], c['y'], c['x'] + c['w'], c['y'] + c['h']], radius=c['k'] * min(c['w'], c['h']) / 2, outline=col, width=max(1, int(round(c['th']))))
        elif t == 'rl': d.rectangle([c['x'], c['y'], c['x'] + c['w'], c['y'] + c['h']], outline=col, width=max(1, int(round(c['th']))))
        elif t == 'line': d.line([tuple(c['a']), tuple(c['b'])], fill=col, width=max(1, int(round(c['th']))))
        elif t == 'circle': d.ellipse([c['x'] - c['r'], c['y'] - c['r'], c['x'] + c['r'], c['y'] + c['r']], fill=col)
        elif t == 'circlel': d.ellipse([c['x'] - c['r'], c['y'] - c['r'], c['x'] + c['r'], c['y'] + c['r']], outline=col, width=2)
        elif t == 'vignette':
            yy, xx = np.mgrid[0:H, 0:W]; r = np.sqrt(((xx / W - 0.5) * 2) ** 2 + ((yy / H - 0.5) * 2) ** 2) / 1.4142
            a = np.clip((r - 0.45) / 0.55, 0, 1) ** 1.6 * 0.9 * (col[3] / 255.0)
            arr = np.asarray(img).astype(np.float32) * (1 - a[..., None]); img.paste(Image.fromarray(arr.astype(np.uint8)))
            d = ImageDraw.Draw(img, 'RGBA')
        elif t == 'text':
            f = font(c['s']); x = c['x']
            for ch in c['str']:
                d.text((x, c['y']), ch, font=f, fill=col); x += f.getlength(ch) + c['sp']
    img.save(out)
src, dst = sys.argv[1], sys.argv[2]; os.makedirs(dst, exist_ok=True)
for p in sorted(glob.glob(os.path.join(src, '*.json'))):
    name = os.path.basename(p)[:-5]; W, H = [int(v) for v in name.split('_')[-1].split('x')] if 'x' in name.split('_')[-1] else (1280, 720)
    render(json.load(open(p)), W, H, os.path.join(dst, name + '.png')); print('rendered', name)
