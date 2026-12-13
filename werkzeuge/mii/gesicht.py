#!/usr/bin/env python3
"""Mii-Gesicht (Maskentextur) aus der Mii-Ressource eines Spiels zeichnen – Prototyp für den Editor.

Aufruf: gesicht.py <RFLRes01.arc> <ausgabe.png> [feld=wert ...]
Felder wie in RFLiCharInfo: eye_type, eye_color, eye_scale, eye_rotate, eye_x, eye_y, eyebrow_*,
mouth_type, mouth_color, mouth_scale, mouth_y, mustache, beard_color, beard_scale, beard_y,
mole_type, mole_scale, mole_x, mole_y.

Ablauf wie RFLiMakeTexture/RFLiCapture (RVLFaceLib): Teile als gedrehte, skalierte Rechtecke auf
eine 256×256-Fläche, Reihenfolge Schnurrbart, Mund, Brauen, Augen, Muttermal; jedes spätere Teil
liegt UNTER den früheren (Blend INVDSTALPHA/DSTALPHA).
"""
import math, struct, sys, zlib

ARCHIVE = ['Beard', 'Eye', 'Eyebrow', 'Faceline', 'FaceTex', 'ForeHead', 'Glass', 'GlassTex', 'Hair',
           'Mask', 'Mole', 'Mouth', 'Mustache', 'Nose', 'Nline', 'NlineTex', 'Cap', 'CapTex']

TEX_SCALE_X, TEX_SCALE_Y = 0.88961464, 0.9276675
EYE_ROT_OFFSET = [29, 28, 28, 28, 29, 28, 28, 28, 29, 28, 28, 28, 28, 29, 29, 28, 28,
                  28, 29, 29, 28, 29, 28, 29, 29, 28, 29, 28, 28, 29, 28, 28, 28, 29,
                  29, 29, 28, 28, 29, 29, 29, 28, 28, 29, 29, 29, 29, 29, 28, 28]
EYEBROW_ROT_OFFSET = [26, 26, 27, 25, 26, 25, 26, 25, 28, 25, 26, 24,
                      27, 27, 26, 26, 25, 25, 26, 26, 27, 26, 25, 27]
MOLE_COLOR = (18, 15, 15)
EYE_COLOR1 = [(0, 0, 0), (124, 128, 128), (112, 80, 64), (112, 110, 64), (88, 104, 184), (72, 128, 104)]
HAIR_COLOR = [(30, 26, 24), (56, 32, 21), (85, 38, 23), (112, 64, 36), (114, 114, 120), (73, 54, 26),
              (122, 89, 40), (193, 159, 100)]  # Brauen und Bart
MOUTH_COLOR0 = [(190, 78, 38), (216, 48, 40), (207, 68, 71)]
MOUTH_COLOR1 = [(113, 42, 4), (120, 21, 16), (126, 37, 40)]


class Ressource:
    def __init__(self, pfad):
        d = open(pfad, 'rb').read()
        if d[:4] == b'\x55\xaa\x38\x2d':  # U8-Archiv: erste Datei ist RFL_Res.dat
            off, size = struct.unpack('>II', d[0x30:0x38])
            d = d[off:off + size]
        self.d = d

    def datei(self, archiv, index):
        d = self.d
        a = struct.unpack('>I', d[(ARCHIVE.index(archiv) + 1) * 4:][:4])[0]
        anzahl = struct.unpack('>H', d[a:a + 2])[0]
        tab = struct.unpack('>%dI' % (anzahl + 1), d[a + 4:a + 8 + anzahl * 4])
        start = a + 8 + anzahl * 4
        return d[start + tab[index]:start + tab[index + 1]]


def textur(daten):
    """GX-Textur → (breite, höhe, [(r,g,b,a)] zeilenweise)."""
    fmt = daten[0]
    w, h = struct.unpack('>HH', daten[2:6])
    img = daten[struct.unpack('>I', daten[0x1C:0x20])[0]:]
    px = [(0, 0, 0, 0)] * (w * h)
    bw, bh = {0: (8, 8), 1: (8, 4), 2: (8, 4), 3: (4, 4), 5: (4, 4)}[fmt]
    pos = 0
    for by in range(0, h, bh):
        for bx in range(0, w, bw):
            for y in range(by, by + bh):
                for x in range(bx, bx + bw):
                    if fmt == 0:  # I4
                        b = img[pos // 2]
                        v = (b >> 4) if pos % 2 == 0 else (b & 15)
                        v *= 17
                        p = (v, v, v, v)
                        pos += 1
                    elif fmt == 1:  # I8
                        v = img[pos]
                        p = (v, v, v, v)
                        pos += 1
                    elif fmt == 2:  # IA4
                        b = img[pos]
                        i, a = (b & 15) * 17, (b >> 4) * 17
                        p = (i, i, i, a)
                        pos += 1
                    elif fmt == 3:  # IA8
                        a, i = img[pos], img[pos + 1]
                        p = (i, i, i, a)
                        pos += 2
                    else:  # RGB5A3
                        v = img[pos] << 8 | img[pos + 1]
                        pos += 2
                        if v & 0x8000:
                            p = (((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31, 255)
                        else:
                            p = (((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17, ((v >> 12) & 7) * 255 // 7)
                    if x < w and y < h:
                        px[y * w + x] = p
    return w, h, px, daten[6], daten[7]  # wrapS, wrapT (0 klemmen, 1 wiederholen, 2 spiegeln)


def teile(info, aufl=256):
    """RFLiSetFaceParts: (textur-name, x, y, b, h, winkel, ursprung) in Pixeln."""
    u = aufl / 64.0
    dim = lambda s: 1.0 + 0.4 * s
    ang = lambda r: (360.0 / 32.0) * (r % 32)
    i = info
    eye_x = 0 + TEX_SCALE_X * i['eye_x']
    eye_y = 18.451525 + 1.16 * TEX_SCALE_Y * i['eye_y']
    eye_w, eye_h = 342 / 64 * dim(i['eye_scale']), 288 / 64 * dim(i['eye_scale'])
    eye_a = ang(i['eye_rotate'] + EYE_ROT_OFFSET[i['eye_type']])
    br_x = 0 + TEX_SCALE_X * i['eyebrow_x']
    br_y = 16.549807 + 1.16 * TEX_SCALE_Y * i['eyebrow_y']
    br_w, br_h = 324 / 64 * dim(i['eyebrow_scale']), 288 / 64 * dim(i['eyebrow_scale'])
    br_a = ang(i['eyebrow_rotate'] + EYEBROW_ROT_OFFSET[i['eyebrow_type']])
    mo_y = 29.25885 + 1.16 * TEX_SCALE_Y * i['mouth_y']
    mo_w, mo_h = 396 / 64 * dim(i['mouth_scale']), 288 / 64 * dim(i['mouth_scale'])
    mu_y = 31.763554 + 1.16 * TEX_SCALE_Y * i['beard_y']
    mu_w, mu_h = 288 / 64 * dim(i['beard_scale']), 576 / 64 * dim(i['beard_scale'])
    ml_x = 17.766165 + 2.0 * TEX_SCALE_X * i['mole_x']
    ml_y = 17.95986 + 1.16 * TEX_SCALE_Y * i['mole_y']
    ml_w = ml_h = 0 + dim(i['mole_scale'])
    R, L, C = 'R', 'L', 'C'
    # Zeichenreihenfolge wie RFLiCapture
    return [
        ('mustache', 32 * u, mu_y * u, mu_w * u, mu_h * u, 0.0, R),
        ('mustache', 32 * u, mu_y * u, mu_w * u, mu_h * u, 0.0, L),
        ('mouth', 32 * u, mo_y * u, mo_w * u, mo_h * u, 0.0, C),
        ('eyebrow', u * (32 - br_x), br_y * u, br_w * u, br_h * u, br_a, R),
        ('eyebrow', u * (32 + br_x), br_y * u, br_w * u, br_h * u, 360 - br_a, L),
        ('eye', u * (32 - eye_x), eye_y * u, eye_w * u, eye_h * u, eye_a, R),
        ('eye', u * (32 + eye_x), eye_y * u, eye_w * u, eye_h * u, 360 - eye_a, L),
        ('mole', ml_x * u, ml_y * u, ml_w * u, ml_h * u, 0.0, C),
    ]


def farbe(name, p, info):
    """TEV-Stufen aus RFLiSetTev4*: Kanäle der Textur einfärben."""
    r, g, b, a = (c / 255 for c in p)
    if name == 'eye':
        c0 = {9: (255, 130, 0), 20: (0, 255, 255)}.get(info['eye_type'], (0, 0, 0))
        c1 = EYE_COLOR1[info['eye_color']]
        rgb = [min(1.0, r * c0[k] / 255 + b * c1[k] / 255 + g) for k in range(3)]
    elif name == 'mouth':
        c0, c1 = MOUTH_COLOR0[info['mouth_color']], MOUTH_COLOR1[info['mouth_color']]
        rgb = [min(1.0, r * c0[k] / 255 + g * c1[k] / 255 + b) for k in range(3)]
    elif name == 'eyebrow':
        rgb = [c / 255 for c in HAIR_COLOR[info['eyebrow_color']]]
    elif name == 'mustache':
        rgb = [c / 255 for c in HAIR_COLOR[info['beard_color']]]
    else:
        rgb = [c / 255 for c in MOLE_COLOR]
    return rgb, a


def zeichnen(res, info, aufl=256):
    bild = [[0.0, 0.0, 0.0, 0.0] for _ in range(aufl * aufl)]  # vormultipliziert
    tex = {
        'eye': textur(res.datei('Eye', info['eye_type'])),
        'eyebrow': textur(res.datei('Eyebrow', info['eyebrow_type'])),
        'mouth': textur(res.datei('Mouth', info['mouth_type'])),
        'mustache': textur(res.datei('Mustache', info['mustache'])),
        'mole': textur(res.datei('Mole', info['mole_type'])),
    }
    for name, x, y, w, h, winkel, ursprung in teile(info, aufl):
        tw, th, px = tex[name][:3]
        base = {'C': -0.5, 'R': -1.0, 'L': 0.0}[ursprung]
        spiegeln = ursprung == 'L'
        rad = math.radians(winkel)
        cs, sn = math.cos(rad), math.sin(rad)
        # Punkt = T(x,y) · S(texscale) · R · S(w,h) · lokal  →  umkehren
        ecken = []
        for lx, ly in ((base, -0.5), (base + 1, -0.5), (base + 1, 0.5), (base, 0.5)):
            px_, py_ = lx * w, ly * h
            rx, ry = cs * px_ - sn * py_, sn * px_ + cs * py_
            ecken.append((rx * TEX_SCALE_X + x, ry * TEX_SCALE_Y + y))
        x0 = max(0, int(min(e[0] for e in ecken))); x1 = min(aufl - 1, int(max(e[0] for e in ecken)) + 1)
        y0 = max(0, int(min(e[1] for e in ecken))); y1 = min(aufl - 1, int(max(e[1] for e in ecken)) + 1)
        for py in range(y0, y1 + 1):
            for qx in range(x0, x1 + 1):
                ux = ((qx + 0.5) - x) / TEX_SCALE_X
                uy = ((py + 0.5) - y) / TEX_SCALE_Y
                lx = (cs * ux + sn * uy) / w if w else 9
                ly = (-sn * ux + cs * uy) / h if h else 9
                if not (base <= lx <= base + 1 and -0.5 <= ly <= 0.5):
                    continue
                s = lx - base
                if spiegeln:
                    s = 1 - s
                t = ly + 0.5
                tx = min(tw - 1, int(s * tw)); ty = min(th - 1, int(t * th))
                rgb, a = farbe(name, px[ty * tw + tx], info)
                if a <= 0:
                    continue
                d = bild[py * aufl + qx]
                frei = 1 - d[3]  # unter das Vorhandene legen
                for k in range(3):
                    d[k] += rgb[k] * a * frei
                d[3] += a * frei
    return bild


def png(pfad, bild, aufl, hintergrund=(242, 205, 170)):
    roh = bytearray()
    for y in range(aufl):
        roh.append(0)
        for x in range(aufl):
            r, g, b, a = bild[y * aufl + x]
            for k, c in enumerate((r, g, b)):
                roh.append(int(min(1, c + hintergrund[k] / 255 * (1 - a)) * 255))
    def block(art, daten):
        return struct.pack('>I', len(daten)) + art + daten + struct.pack('>I', zlib.crc32(art + daten) & 0xFFFFFFFF)
    open(pfad, 'wb').write(b'\x89PNG\r\n\x1a\n' + block(b'IHDR', struct.pack('>IIBBBBB', aufl, aufl, 8, 2, 0, 0, 0))
                           + block(b'IDAT', zlib.compress(bytes(roh), 9)) + block(b'IEND', b''))


STANDARD = dict(eye_type=2, eye_color=0, eye_scale=4, eye_rotate=4, eye_x=2, eye_y=12,
                eyebrow_type=6, eyebrow_color=1, eyebrow_scale=4, eyebrow_rotate=6, eyebrow_x=2, eyebrow_y=10,
                mouth_type=23, mouth_color=0, mouth_scale=4, mouth_y=13,
                mustache=0, beard_color=0, beard_scale=4, beard_y=10,
                mole_type=0, mole_scale=4, mole_x=2, mole_y=20)

if __name__ == '__main__':
    res = Ressource(sys.argv[1])
    info = dict(STANDARD)
    for a in sys.argv[3:]:
        k, v = a.split('=')
        info[k] = int(v)
    png(sys.argv[2], zeichnen(res, info), 256)
