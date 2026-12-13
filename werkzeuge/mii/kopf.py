#!/usr/bin/env python3
"""Mii-Kopf in 3D aus der Mii-Ressource eines Spiels zeichnen – Prototyp für die Editor-Vorschau.

Aufruf: kopf.py <RFLRes01.arc> <ausgabe.png> [feld=wert ...]
Zusätzlich zu den Feldern aus gesicht.py: faceline_type, faceline_color, faceline_texture,
hair_type, hair_color, hair_flip, nose_type, nose_scale, nose_y, beard_type, glass_type,
glass_color, glass_scale, glass_y, fav_color.

Aufbau wie RFLiInitCharModelRes / RFLDrawOpaCore / RFLDrawXluCore (RVLFaceLib).
"""
import math, struct, sys
import gesicht as G

FACELINE_COLOR = [(240, 216, 196), (255, 188, 128), (216, 136, 80), (255, 176, 144), (152, 80, 48), (82, 46, 28)]
GLASS_COLOR = [(16, 16, 16), (96, 56, 16), (152, 24, 16), (32, 48, 96), (144, 88, 0), (96, 88, 80)]
FAV_COLOR = [(184, 64, 48), (240, 120, 40), (248, 216, 32), (128, 200, 40), (0, 116, 40), (32, 72, 152),
             (64, 160, 216), (232, 96, 120), (112, 44, 168), (72, 56, 24), (224, 224, 224), (24, 24, 20)]


def form(daten, mit_txc, transform=None, spiegeln=False):
    """Form-Datei → (eckpunkte, normalen, txc, dreiecke[(i,j,k) je mit (pos,nrm,txc)], anker)."""
    p = 4
    anker = None
    if daten[:4] == b'face':
        anker = [struct.unpack('>3f', daten[p + 12 * k:p + 12 * k + 12]) for k in range(3)]
        p += 36
    n = struct.unpack('>H', daten[p:p + 2])[0]
    if n == 0:
        return [], [], [], [], anker
    p += 2
    pos = []
    for k in range(n):
        x, y, z = struct.unpack('>3h', daten[p:p + 6]); p += 6
        if transform:
            s, (tx, ty, tz) = transform
            si, txi, tyi, tzi = int(256 * s), int(256 * tx), int(256 * ty), int(256 * tz)
            x = txi + (((-x if spiegeln else x) * si) >> 8)
            y = tyi + ((y * si) >> 8)
            z = tzi + ((z * si) >> 8)
        elif spiegeln:
            x = -x
        pos.append((x / 256, y / 256, z / 256))
    m = struct.unpack('>H', daten[p:p + 2])[0]; p += 2
    nrm = []
    for k in range(m):
        x, y, z = struct.unpack('>3h', daten[p:p + 6]); p += 6
        nrm.append(((-x if spiegeln else x) / 16384, y / 16384, z / 16384))
    txc = []
    if mit_txc:
        t = struct.unpack('>H', daten[p:p + 2])[0]; p += 2
        for k in range(t):
            s_, t_ = struct.unpack('>2h', daten[p:p + 4]); p += 4
            txc.append((s_ / 8192, t_ / 8192))
    prims = daten[p]; p += 1
    dreiecke = []
    for _ in range(prims):
        anzahl, art = daten[p], daten[p + 1]; p += 2
        v = []
        for _ in range(anzahl):
            if mit_txc:
                v.append((daten[p], daten[p + 1], daten[p + 2])); p += 3
            else:
                v.append((daten[p], daten[p + 1], None)); p += 2
        if art == 0x90:  # Dreiecke
            dreiecke += [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v) - 2, 3)]
        elif art == 0x98:  # Streifen
            for i in range(len(v) - 2):
                dreiecke.append((v[i], v[i + 1], v[i + 2]) if i % 2 == 0 else (v[i + 1], v[i], v[i + 2]))
        elif art == 0xA0:  # Fächer
            dreiecke += [(v[0], v[i], v[i + 1]) for i in range(1, len(v) - 1)]
        elif art == 0x80:  # Vierecke
            for i in range(0, len(v) - 3, 4):
                dreiecke += [(v[i], v[i + 1], v[i + 2]), (v[i], v[i + 2], v[i + 3])]
    return pos, nrm, txc, dreiecke, anker


class Leinwand:
    def __init__(self, groesse, mitte_y, massstab):
        self.n = groesse
        self.farbe = [(1.0, 1.0, 1.0)] * (groesse * groesse)
        self.z = [-1e9] * (groesse * groesse)
        self.my, self.ms = mitte_y, massstab

    def proj(self, p):
        x, y, z = p
        return (self.n / 2 + x * self.ms, self.n / 2 - (y - self.my) * self.ms, z)

    def dreieck(self, ecken, schatten, durchsichtig=False):
        """ecken: [(bildpunkt, attribut)], schatten(attribute interpoliert) → (rgb, a)."""
        (a, aa), (b, ba), (c, ca) = ecken
        x0 = max(0, int(min(a[0], b[0], c[0]))); x1 = min(self.n - 1, int(max(a[0], b[0], c[0])) + 1)
        y0 = max(0, int(min(a[1], b[1], c[1]))); y1 = min(self.n - 1, int(max(a[1], b[1], c[1])) + 1)
        flaeche = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(flaeche) < 1e-9:
            return
        for py in range(y0, y1 + 1):
            for px in range(x0, x1 + 1):
                qx, qy = px + 0.5, py + 0.5
                w0 = ((b[0] - qx) * (c[1] - qy) - (b[1] - qy) * (c[0] - qx)) / flaeche
                w1 = ((c[0] - qx) * (a[1] - qy) - (c[1] - qy) * (a[0] - qx)) / flaeche
                w2 = 1 - w0 - w1
                if w0 < 0 or w1 < 0 or w2 < 0:
                    continue
                z = w0 * a[2] + w1 * b[2] + w2 * c[2]
                i = py * self.n + px
                if z < self.z[i] - (0.05 if durchsichtig else 0):
                    continue
                attr = [w0 * aa[k] + w1 * ba[k] + w2 * ca[k] for k in range(len(aa))]
                rgb, alpha = schatten(attr)
                if alpha <= 0:
                    continue
                alt = self.farbe[i]
                self.farbe[i] = tuple(rgb[k] * alpha + alt[k] * (1 - alpha) for k in range(3))
                if not durchsichtig:
                    self.z[i] = z


def licht(n):
    l = (0.25, 0.45, 0.86)
    lang = math.sqrt(sum(x * x for x in n)) or 1
    d = max(0.0, sum(n[k] * l[k] for k in range(3)) / lang)
    return 0.45 + 0.6 * d


def wickeln(v, modus):
    if modus == 1:
        return v % 1.0
    if modus == 2:
        v = v % 2.0
        return 2.0 - v if v > 1.0 else v
    return v


def probe(tex, s, t):
    tw, th, px = tex[:3]
    s, t = wickeln(s, tex[3]), wickeln(t, tex[4])
    x = min(tw - 1, max(0, int(s * tw))); y = min(th - 1, max(0, int(t * th)))
    r, g, b, a = px[y * tw + x]
    return r / 255, g / 255, b / 255, a / 255


def zeichnen(res, info, groesse=256):
    i = info
    face = form(res.datei('Faceline', i['faceline_type']), True)
    nose_tr, beard_tr, hair_tr = face[4]
    hair_t = (1.0, hair_tr)
    teile = []  # (name, form)
    teile.append(('beard', form(res.datei('Beard', i['beard_type']), False, (1.0, beard_tr))))
    nase_s = 0.4 + 0.175 * i['nose_scale']
    nase_t = (nose_tr[0], nose_tr[1] - 1.5 * (i['nose_y'] - 8), nose_tr[2])
    teile.append(('nose', form(res.datei('Nose', i['nose_type']), False, (nase_s, nase_t))))
    teile.append(('forehead', form(res.datei('ForeHead', i['hair_type']), False, hair_t, i['hair_flip'])))
    teile.append(('hair', form(res.datei('Hair', i['hair_type']), False, hair_t, i['hair_flip'])))
    teile.append(('cap', form(res.datei('Cap', i['hair_type']), True, hair_t, i['hair_flip'])))
    teile.append(('face', face))
    teile.append(('mask', form(res.datei('Mask', i['faceline_type']), True)))
    teile.append(('noseline', form(res.datei('Nline', i['nose_type']), True, (nase_s, nase_t))))
    if i['glass_type']:
        glas_s = 0.15 * i['glass_scale'] + 0.4
        glas_t = (nose_tr[0], 5.0 + nose_tr[1] - 1.5 * (i['glass_y'] - 11), 2.0 + nose_tr[2])
        teile.append(('glass', form(res.datei('Glass', 0), True, (glas_s, glas_t))))

    # Gesichtsmaske (Augen, Brauen, Mund …) aus gesicht.py
    maske_px = G.zeichnen(res, info, 256)
    def entmult(p):  # vormultipliziert → gerade
        a = p[3]
        return tuple(int(min(1, (c / a) if a else 0) * 255) for c in p[:3]) + (int(a * 255),)
    maske = (256, 256, [entmult(p) for p in maske_px], 0, 0)
    facetex = G.textur(res.datei('FaceTex', i['faceline_texture']))
    captex = G.textur(res.datei('CapTex', i['hair_type']))
    nlinetex = G.textur(res.datei('NlineTex', i['nose_type']))
    glastex = G.textur(res.datei('GlassTex', i['glass_type']))

    haut = [c / 255 for c in FACELINE_COLOR[i['faceline_color']]]
    haar = [c / 255 for c in G.HAIR_COLOR[i['hair_color']]]
    bart = [c / 255 for c in G.HAIR_COLOR[i['beard_color']]]

    # Rahmen aus Kopfform + Frisur
    alle = [p for _, f in teile for p in f[0]]
    ys = [p[1] for p in alle]
    xs = [p[0] for p in alle]
    mitte = (max(ys) + min(ys)) / 2
    massstab = 0.86 * groesse / max(max(ys) - min(ys), max(xs) - min(xs))
    lw = Leinwand(groesse, mitte, massstab)

    def opak(farbe):
        return lambda a: ([farbe[k] * licht(a[0:3]) for k in range(3)], 1.0)

    for name, (pos, nrm, txc, dreiecke, _) in teile:
        if not dreiecke:
            continue
        durchsichtig = name in ('mask', 'noseline', 'glass')
        if name == 'beard':
            sch = opak(bart)
        elif name in ('nose', 'forehead'):
            sch = opak(haut)
        elif name == 'hair':
            sch = opak(haar)
        elif name == 'cap':
            fav = [c / 255 for c in FAV_COLOR[i['fav_color']]]
            sch = lambda a: ([min(1, fav[k] * (1 + probe(captex, a[3], a[4])[k])) * licht(a[0:3]) for k in range(3)], 1.0)
        elif name == 'face':
            def sch(a):
                r, g, b, al = probe(facetex, a[3], a[4])
                tc, ta = (r, al, b), g  # Swap-Tabelle R,A,B,G
                return [(haut[k] * (1 - ta) + tc[k] * ta) * licht(a[0:3]) for k in range(3)], 1.0
        elif name == 'mask':
            sch = lambda a: (probe(maske, a[3], a[4])[:3], probe(maske, a[3], a[4])[3])
        elif name == 'noseline':
            sch = lambda a: ([0, 0, 0], probe(nlinetex, a[3], a[4])[3])
        else:  # Brille
            gl = [c / 255 for c in GLASS_COLOR[i['glass_color']]]
            sch = lambda a: ([gl[k] * probe(glastex, a[3], a[4])[k] for k in range(3)], probe(glastex, a[3], a[4])[3])
        for tri in dreiecke:
            ecken = []
            for (pi, ni, ti) in tri:
                if pi >= len(pos):
                    break
                n_ = nrm[ni] if ni is not None and ni < len(nrm) else (0, 0, 1)
                t_ = txc[ti] if ti is not None and ti < len(txc) else (0, 0)
                ecken.append((lw.proj(pos[pi]), (n_[0], n_[1], n_[2], t_[0], t_[1])))
            if len(ecken) == 3:
                lw.dreieck(ecken, sch, durchsichtig)
    return lw


def png(pfad, lw):
    import zlib
    n = lw.n
    roh = bytearray()
    for y in range(n):
        roh.append(0)
        for x in range(n):
            roh += bytes(int(max(0, min(1, c)) * 255) for c in lw.farbe[y * n + x])
    def block(art, daten):
        return struct.pack('>I', len(daten)) + art + daten + struct.pack('>I', zlib.crc32(art + daten) & 0xFFFFFFFF)
    open(pfad, 'wb').write(b'\x89PNG\r\n\x1a\n' + block(b'IHDR', struct.pack('>IIBBBBB', n, n, 8, 2, 0, 0, 0))
                           + block(b'IDAT', zlib.compress(bytes(roh), 9)) + block(b'IEND', b''))


STANDARD = dict(G.STANDARD, faceline_type=0, faceline_color=0, faceline_texture=0, hair_type=33, hair_color=1,
                hair_flip=0, nose_type=1, nose_scale=4, nose_y=9, beard_type=0, glass_type=0, glass_color=0,
                glass_scale=4, glass_y=10, fav_color=0)

if __name__ == '__main__':
    res = G.Ressource(sys.argv[1])
    info = dict(STANDARD)
    for a in sys.argv[3:]:
        k, v = a.split('=')
        info[k] = int(v)
    png(sys.argv[2], zeichnen(res, info, 256))
