"""Sample library, loop generator and bindings to the C++ analysis core."""
import ctypes, glob, os, re
import numpy as np, soundfile as sf
from scipy.signal import resample_poly, butter, sosfilt

SR = 44100
CLASSES = ["Kick","Snare","Clap","ClosedHat","OpenHat","Tom","Crash","Ride","Rim","Perc","Shaker"]
ROOT = os.environ.get("DLS_SAMPLES", "/opt/s")

RULES = [  # first match wins
    (r"beats_|guitar|whistle|zap|^fx|swish|roll|brush", None),
    (r"cowbell|conga|bongo|clave|wood|agogo|djembe|sangban|dununba|kenkeni|cajon|waterglass|triangle|tabla", "Perc"),
    (r"shaker|maraca|tambour", "Shaker"),
    (r"clap|snap", "Clap"),
    (r"ride[ -]*bell|paiste bell|ride-cup|^bell$|crash/ride", "Ride"),
    (r"rim ?shot|snare_rim", "Snare"),
    (r"stick|rim", "Rim"),
    (r"semi", "OpenHat"),
    (r"(hat|hh|hi-hat|hihat).*(open|op\b)|(open|op)\w*.*(hat|hh)|side ohh|hi hat free|cymbal_open|elec_cymbal", "OpenHat"),
    (r"hat|hh|cymbal_closed|cymbal_pedal", "ClosedHat"),
    (r"tom", "Tom"),
    (r"snare|sn_|snr", "Snare"),
    (r"kick|bass ?drum|bassdrum|bd_|drum_bass", "Kick"),
    (r"ride", "Ride"),
    (r"crash|splash|china|cymbal", "Crash"),
]
def label(name):
    n = name.lower().strip()
    for rx, c in RULES:
        if re.search(rx, n): return c
    return None

def library():
    """list of (kit, instrument id, class, path)"""
    out, u = [], ROOT + "/x/usr/share/"
    for f in sorted(glob.glob(u + "hydrogen/data/drumkits/*/drumkit.xml")):
        kit = f.split("/")[-2]; t = open(f, errors="ignore").read()
        for ins in re.findall(r"<instrument>(.*?)</instrument>", t, re.S):
            m = re.search(r"<name>(.*?)</name>", ins, re.S)
            c = label(m.group(1)) if m else None
            if kit == "HardElectro1" and m and m.group(1) == "Side HH": c = "ClosedHat"
            if c:
                for fn in set(re.findall(r"<filename>(.*?)</filename>", ins)):
                    p = os.path.join(os.path.dirname(f), fn.replace("&amp;", "&").replace("&quot;", '"'))
                    if os.path.exists(p): out.append((kit, kit + "/" + m.group(1), c, p))
    for kit, d in (("lmms", "lmms/samples/drums/*"), ("sonicpi", "sonic-pi/samples/*")):
        for p in sorted(glob.glob(u + d)):
            b = os.path.splitext(os.path.basename(p))[0]
            if kit == "sonicpi" and not re.match(r"bd_|sn_|drum_|elec_.*(snare|kick|tom|cymbal)|perc_snap|tabla|elec_(triangle|wood)", b): continue
            c = label(b)
            if c: out.append((kit, kit + "/" + b, c, p))
    t9 = {"BT":"Kick","ST":"Snare","HT":"Tom","MT":"Tom","LT":"Tom","HHCD":"ClosedHat","HHOD":"OpenHat","OPCL":"OpenHat","CLOP":None,"CSHD":"Crash","RIDE":"Ride","RIM":"Rim","HANDCLP":"Clap","HCLP":"Clap"}
    t8 = {"BD":"Kick","SD":"Snare","CB":"Perc","CH":"ClosedHat","CL":"Perc","CP":"Clap","CY":"Crash","HC":"Perc","HT":"Tom","LC":"Perc","LT":"Tom","MA":"Shaker","MC":"Perc","MT":"Tom","OH":"OpenHat","RS":"Rim"}
    for kit, tab in (("tr-909", t9), ("tr-808", t8)):
        for p in sorted(glob.glob(f"{ROOT}/npm/{kit}/**/*.[wW][aA][vV]", recursive=True)):
            b = os.path.basename(p).upper()
            for k in sorted(tab, key=len, reverse=True):
                if b.startswith(k):
                    if tab[k]: out.append((kit, kit + "/" + b, tab[k], p))
                    break
    return out

_cache = {}
def load(p):
    if p not in _cache:
        try: x, sr = sf.read(p, always_2d=True)
        except sf.LibsndfileError: _cache[p] = None; return None
        x = x.mean(1).astype(np.float32)
        if sr != SR:
            g = np.gcd(sr, SR); x = resample_poly(x, SR // g, sr // g).astype(np.float32)
        pk = np.abs(x).max() if len(x) else 0
        if pk < 1e-4: _cache[p] = None; return None
        x = x / pk
        first = int(np.argmax(np.abs(x) > 0.02)); x = x[max(0, first - 20):][:SR * 2]
        _cache[p] = x if len(x) > 300 else None
    return _cache[p]

class Bank:
    def __init__(self, lib):
        self.by = {c: {} for c in CLASSES}
        for kit, ins, c, p in lib: self.by[c].setdefault(kit, []).append((ins, p))
    def pick(self, rng, c, kit=None):
        for _ in range(50):
            kits = [kit] if kit in self.by[c] else list(self.by[c]); k = kits[rng.integers(len(kits))]
            ins, p = self.by[c][k][rng.integers(len(self.by[c][k]))]
            x = load(p)
            if x is not None: return ins, x
        raise RuntimeError(c)

def spec(x): return np.abs(np.fft.rfft(x * np.hanning(len(x)), 4096)) ** 2
EDGES = np.geomspace(4, 1500, 17).astype(int)
def bands(x):
    s = spec(x); return np.add.reduceat(s, EDGES)[:-1]

def make_loop(rng, bank):
    """-> audio, [(sample position, {classes}, group key)]"""
    bpm = rng.uniform(75, 175); steps = int(rng.choice([16, 16, 32])); st = SR * 60 / bpm / 4
    n = int(steps * st); hits = {}
    main = rng.choice(sorted(bank.by['Kick'])) if rng.random() < 0.6 else None   # mostly one kit per loop
    def inst(c):
        ins, x = bank.pick(rng, c, main)
        if rng.random() < 0.5:
            r = 2 ** (rng.uniform(-3, 3) / 12); x = np.interp(np.arange(0, len(x) - 1, r), np.arange(len(x)), x).astype(np.float32)
        if rng.random() < 0.35:
            d = rng.uniform(0.05, 0.4); x = x * np.exp(-np.arange(len(x)) / SR / d)
        return c, ins, x
    def put(i, s, v):
        hits.setdefault(int(s) % steps, []).append((i, v))
    k, s = inst("Kick"), inst(rng.choice(["Snare", "Snare", "Snare", "Clap", "Rim"]))
    vel = lambda lo=0.7: rng.uniform(lo, 1)
    for b in range(0, steps, 4):
        four = rng.random() < 0.5
        if four or b % 8 == 0: put(k, b, vel())
        if b % 8 == 4: put(s, b, vel())
    for q in range(steps):
        if rng.random() < 0.10: put(k, q, vel(0.5))
        if rng.random() < 0.07: put(s, q, rng.uniform(0.15, 0.8))
    if rng.random() < 0.85:
        h = inst(rng.choice(["ClosedHat", "ClosedHat", "ClosedHat", "Shaker", "Ride"])); every = int(rng.choice([1, 2, 2, 4])); g = rng.uniform(0.2, 0.75)
        off = 2 if every == 4 else 0
        for q in range(off, steps, every):
            if rng.random() < 0.9: put(h, q, g * vel(0.5))
    for c, pr in (("OpenHat", .5), ("Tom", .3), ("Crash", .25), ("Ride", .15), ("Rim", .25), ("Perc", .4), ("Clap", .25), ("Snare", .2), ("Shaker", .12), ("Tom", .15)):
        if rng.random() < pr:
            z = inst(c); g = rng.uniform(0.3, 0.9)
            for q in rng.choice(steps, int(rng.integers(1, 5)), replace=False): put(z, q, g * vel(0.6))
    swing = rng.uniform(0, 0.3) * st if rng.random() < 0.3 else 0
    out = np.zeros(n + SR * 2, np.float32); ev = []
    gains = {}
    for q in sorted(hits):
        base = int(q * st + (swing if q % 2 else 0) + rng.uniform(0, 0.02) * st); parts = {}
        tail = bands(out[base:base + 3000].copy())
        for (c, ins, x), v in hits[q]:
            if ins in parts: continue
            g = gains.setdefault(ins, rng.uniform(0.5, 1)); parts[ins] = (c, x, v * g)
            p = base + int(rng.uniform(0, 0.003) * SR)
            out[p:p + len(x)] += x[:len(out) - p] * v * g
        ev.append((base, parts, tail))
    out = out[:n]
    # mix-bus colour
    if rng.random() < 0.5: d = rng.uniform(1, 5); out = np.tanh(out * d) / d
    if rng.random() < 0.4:
        sos = butter(1, rng.uniform(200, 5000), "low" if rng.random() < .5 else "high", fs=SR, output="sos"); out = out + sosfilt(sos, out) * rng.uniform(0.3, 1.5)
    if rng.random() < 0.15: out = sosfilt(butter(4, rng.uniform(5000, 14000), "low", fs=SR, output="sos"), out)
    if rng.random() < 0.3:
        t = int(rng.uniform(.1, .5) * SR); ir = rng.standard_normal(t) * np.exp(-np.arange(t) / t * 6) ; ir /= np.sqrt((ir ** 2).sum())
        from scipy.signal import fftconvolve
        out = out + fftconvolve(out, ir)[:n] * rng.uniform(.03, .2)
    out = out + rng.standard_normal(n) * 10 ** rng.uniform(-5, -2.7)
    out = (out / np.abs(out).max() * rng.uniform(0.3, 1)).astype(np.float32)
    res = []
    for p, parts, tail in ev:
        if p > n - 1500: continue
        es = {i: bands((x * g)[:3000]) for i, (c, x, g) in parts.items()}
        tot = sum(es.values()) + tail + 1e-9
        audible = {i for i, e in es.items() if (e / tot * np.clip(tot / tot.max() * 300, 0, 1)).max() > 0.5}
        if audible: res.append((p, {parts[i][0] for i in audible}, "+".join(sorted(audible))))
    return out, res

class Core:
    def __init__(self, path):
        self.l = ctypes.CDLL(path); self.nf = self.l.dls_num_features()
    @staticmethod
    def f(x): return x.ctypes.data_as(ctypes.POINTER(ctypes.c_float))
    @staticmethod
    def i(x): return x.ctypes.data_as(ctypes.POINTER(ctypes.c_int))
    def onsets(self, x, sens=0.5):
        o = np.zeros(2000, np.int32); n = self.l.dls_onsets(self.f(x), len(x), ctypes.c_double(SR), ctypes.c_float(sens), self.i(o), 2000); return o[:n].copy()
    def features(self, x, on):
        on = np.asarray(on, np.int32); out = np.zeros((len(on), self.nf), np.float32)
        self.l.dls_features(self.f(x), len(x), ctypes.c_double(SR), self.i(on), len(on), self.f(out)); return out
    def analyse(self, x, sens=.5, grouping=.5, on=()):
        on = np.asarray(on, np.int32); s = np.zeros(2000, np.int32); g = np.zeros(2000, np.int32); p = np.zeros((2000, len(CLASSES)), np.float32)
        b = ctypes.create_string_buffer(20000); bpm = ctypes.c_double()
        n = self.l.dls_analyse(self.f(x), len(x), ctypes.c_double(SR), self.i(on), len(on), ctypes.c_float(sens), ctypes.c_float(grouping), self.i(s), self.i(g), self.f(p), 2000, b, 20000, ctypes.byref(bpm))
        return s[:n], g[:n], p[:n], b.value.decode().strip().split("\n"), bpm.value

TEST_KITS = {"GMRockKit", "VariBreaks", "sonicpi", "ElectricEmpireKit", "ForzeeStereo"}
def match(truth, found, tol):
    """greedy one-to-one matching -> list of (truth index, found index)"""
    out, used = [], set()
    for a, t in enumerate(truth):
        if len(found) == 0: break
        j = int(np.argmin(np.abs(found - t)))
        if abs(found[j] - t) <= tol and j not in used: used.add(j); out.append((a, j))
    return out
