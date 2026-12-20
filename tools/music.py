"""Compõe e gera a música de fundo do SaveTide (obra original, sintetizada aqui; sem amostras de terceiros).
Uso: python3 tools/music.py   -> pc/ui/musica.ogg e switch/romfs/musica.wav
Tudo é calculado num círculo de 24 compassos: o fim emenda no começo, inclusive a reverberação."""
import os, subprocess, numpy as np
SR, BPM, BARS = 48000, 84, 24; BEAT = 60 / BPM; N = round(BARS * 4 * BEAT * SR); R = np.random.default_rng(7); out = np.zeros((2, N)); wet = np.zeros((2, N))
f = lambda m: 440 * 2 ** ((m - 69) / 12)
def put(sig, beat, vol, pan=0.0, rev=.3):
    i = (np.arange(len(sig)) + int(beat * BEAT * SR)) % N; a = (pan + 1) * np.pi / 4
    for c, g in ((0, np.cos(a)), (1, np.sin(a))): np.add.at(out[c], i, sig * vol * g); np.add.at(wet[c], i, sig * vol * g * rev)
def t(s): return np.arange(int(s * SR)) / SR
def ease(x, a, r): n = len(x); k = int(a * SR); q = int(r * SR); x[:k] *= .5 - .5 * np.cos(np.pi * np.arange(k) / k); x[n - q:] *= .5 + .5 * np.cos(np.pi * np.arange(q) / q); return x
def vibes(m, s=3.2): # lâmina macia com leve tremor
    x = t(s); w = 2 * np.pi * f(m); y = np.sin(w * x) * np.exp(-x * 1.5) + .16 * np.sin(4 * w * x) * np.exp(-x * 7) + .05 * np.sin(2 * w * x) * np.exp(-x * 3); return ease(y * (1 + .10 * np.sin(2 * np.pi * 4.6 * x)), .005, .3)
def keys(m, s=2.4): # piano elétrico bem abafado
    x = t(s); w = 2 * np.pi * f(m); return ease(np.sin(w * x + .55 * np.exp(-x * 4.5) * np.sin(w * x)) * np.exp(-x * 1.25), .012, .35)
def drop(m, s=.9): # gota: nota curtinha com subida rápida de altura
    x = t(s); return ease(np.sin(2 * np.pi * f(m) * (x + .0016 * np.exp(-x * 40))) * np.exp(-x * 6.5), .004, .15)
def pad(m, s):
    x = t(s); y = sum(np.sin(2 * np.pi * f(m) * d * x + p) for d, p in ((.9985, 0), (1.0, 1.7), (1.0015, 4.1))) / 3; return ease(y, 1.1, 1.3)
def bass(m, s): x = t(s); w = 2 * np.pi * f(m); return ease((np.sin(w * x) + .14 * np.sin(2 * w * x)) * np.exp(-x * .7), .02, .2)
def shaker(): x = t(.07); n = R.normal(size=len(x)); n = np.diff(np.diff(n, prepend=0), prepend=0); return ease(n * np.exp(-x * 60), .006, .02)
# baixo e acorde por compasso
C = {"D": (38, [57, 61, 64, 66]), "Bm": (35, [57, 59, 62, 66]), "G": (31, [57, 59, 62, 66]), "As": (33, [55, 59, 62, 64]), "Fm": (30, [57, 61, 64, 66]), "Em": (40, [55, 59, 62, 66]), "Gm": (31, [58, 62, 64, 67])}
FORM = "D Bm G As D Fm G As  D Bm G As Em Fm G As  Em As Fm Bm G Gm D As".split()
SW = .09 # balanço: a segunda colcheia atrasa um pouquinho
for b, n in enumerate(FORM):
    r, ch = C[n]; o = b * 4
    put(bass(r + 12 if r < 33 else r, 1.9 * BEAT * 1.1), o, .30, 0, .05); put(bass((r + 12 if r < 33 else r) + 7, 1.2 * BEAT), o + 2.5 + SW, .17, 0, .05)
    for k, m in enumerate(ch): put(pad(m, 4 * BEAT + 1.6), o - .4, .050, (-.6, .6, -.25, .25)[k], .5); put(keys(m), o + k * .018, .085, (-.3, .3)[k % 2], .25); put(keys(m, 1.6), o + 2.5 + SW + k * .012, .048, (-.3, .3)[k % 2], .25)
    if 8 <= b < 23: # gotas em arpejo, entram na segunda volta
        for k, (p, i) in enumerate(((.5, 0), (1, 2), (1.5, 3), (3, 1), (3.5, 2))): put(drop(ch[i] + 12), o + p + (SW if p % 1 else 0), .060 * (1 if k % 2 else .8), (-.55, .5, -.2, .6, 0)[k], .55)
    if b % 8 != 7:
        for p in range(8): put(shaker(), o + p / 2 + (SW if p % 2 else 0), .010 * (1.5 if p % 4 == 2 else .8), .35, .1)
# melodia: (tempo, nota, força). Frases curtas com bastante silêncio.
MEL = [(0, 78, 1), (1.5, 76, .7), (2, 69, .7), (4, 73, .9), (5.5, 69, .7), (8, 71, .9), (9, 74, .7), (10.5, 78, .8), (12, 76, 1), (16, 78, .9), (17, 81, .8), (18.5, 78, .7), (20, 76, .9), (21.5, 73, .7), (24, 74, .9), (25.5, 71, .6), (26, 69, .7), (28, 71, .8), (30, 73, .6),
  (32, 81, .9), (33.5, 78, .7), (34, 76, .8), (36, 74, .9), (37.5, 73, .6), (40, 74, .8), (41, 78, .7), (42.5, 83, .8), (44, 81, .9), (48, 83, .8), (49.5, 78, .7), (50, 74, .7), (52, 76, .9), (53.5, 73, .6), (56, 74, .8), (57, 71, .6), (58, 69, .6), (60, 71, .7), (62, 76, .6),
  (64, 74, .8), (66.5, 71, .6), (68, 76, .8), (69, 74, .6), (72, 73, .8), (74, 69, .6), (76, 73, .7), (77, 74, .7), (78, 78, .7), (80, 81, .9), (82.5, 78, .6), (84, 79, .8), (86, 74, .6), (88, 78, .9), (90, 76, .6), (92, 74, .7), (94, 71, .5)]
for p, m, v in MEL: put(vibes(m), p + (SW if p % 1 else 0), .19 * v, .12 * np.sin(p), .5); put(vibes(m, 2), p + .75, .035 * v, -.5, .6) # eco discreto
# sala: ruído que some aos poucos, aplicado em círculo
L = int(2.6 * SR); x = np.arange(L) / SR; F = np.fft.rfftfreq(N, 1 / SR)
for c in (0, 1):
    h = R.normal(size=L) * np.exp(-x * 2.6); h[:int(.018 * SR)] = 0; h /= np.sqrt((h ** 2).sum()); k = np.zeros(N); k[:L] = h; K = np.fft.rfft(k) / (1 + (F / 3200) ** 2) * (F / (F + 180)); out[c] += np.fft.irfft(np.fft.rfft(wet[c]) * K, N) * .9
for c in (0, 1): out[c] = np.fft.irfft(np.fft.rfft(out[c]) / np.sqrt(1 + (F / 9000) ** 4) * (F / (F + 25)), N) # sem agudos ásperos
out = np.tanh(out / np.abs(out).max() * 1.05) * .78
here = os.path.dirname(os.path.abspath(__file__)) + "/.."
E_ = SR // 2; ring = np.concatenate([out[:, -E_:], out, out[:, :E_]], 1) # meio segundo de sobra de cada lado: o navegador repete só o miolo
raw = lambda a: (a.T * 32767).astype("<i2").tobytes()
def ff(a, *o): subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "s16le", "-ar", str(SR), "-ac", "2", "-i", "-", *o], input=raw(a), check=True)
ff(ring, "-c:a", "libopus", "-b:a", "72k", "-metadata", "title=SaveTide", "-metadata", "artist=SaveTide", here + "/pc/ui/musica.ogg")
out = out[:, :N - N % 2]; ff(out, "-ar", "32000", "-c:a", "adpcm_ima_wav", here + "/switch/romfs/musica.wav")
print("laço:", N / SR, "s  pico:", np.abs(out).max(), " emenda:", np.abs(out[:, 0] - out[:, -1]).max(), " maior salto interno:", np.abs(np.diff(out)).max())
