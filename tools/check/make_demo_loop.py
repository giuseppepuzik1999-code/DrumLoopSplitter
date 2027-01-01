"""Synthesises demo-loop.wav (no third-party samples): kick, snare, clap, closed and open hat, tom at 120 BPM."""
import numpy as np, wave, os
SR = 44100; rng = np.random.default_rng(4); t = lambda s: np.arange(int(SR * s)) / SR
def bp(x, lo, hi):
    X = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / SR)
    return np.fft.irfft(X / (1 + (lo / np.maximum(f, 1)) ** 6) ** .5 / (1 + (f / hi) ** 6) ** .5, len(x))
noise = lambda s: rng.standard_normal(int(SR * s))
def kick():  x = t(.38); return np.sin(2 * np.pi * (48 * x + 9 * (1 - np.exp(-x * 32)))) * np.exp(-x * 9) + .25 * bp(noise(.38), 1500, 6000) * np.exp(-x * 400)
def snare(): x = t(.25); return .55 * np.sin(2 * np.pi * (185 * x + 1.5 * (1 - np.exp(-x * 60)))) * np.exp(-x * 20) + .55 * bp(noise(.25), 1200, 9000) * np.exp(-x * 17)
def hat(d, s): x = t(s); m = sum(np.sign(np.sin(2 * np.pi * f * x)) for f in (3205, 4260, 5330, 6150, 7420, 8300)); return .5 * bp(m + noise(s), 7500, 15000) * np.exp(-x * d)
def clap():  x = t(.25); e = sum(np.exp(-np.maximum(x - d, 0) * k) * (x >= d) for d, k in ((0, 250), (.011, 250), (.022, 250), (.032, 22))); return .7 * bp(noise(.25), 900, 3500) * e
def tom():   x = t(.35); return .8 * np.sin(2 * np.pi * (118 * x + 1.6 * (1 - np.exp(-x * 25)))) * np.exp(-x * 9)
K, S, C, H, O, T = kick(), snare(), clap(), hat(70, .1), hat(11, .35), tom()
step = SR * 60 / 120 / 4; out = np.zeros(int(step * 32) + SR)
def put(x, steps, g):
    x = x * np.minimum(1, np.arange(len(x))[::-1] / (SR * .05))   # no click at the end
    for s in steps: i = int(s * step); out[i:i + len(x)] += x * g
put(K, [0, 7, 10, 16, 23, 26], .9); put(S, [4, 20], .85); put(C, [12, 28], .8)
put(H, [2, 6, 8, 9, 14, 18, 22, 24, 25], .45); put(H, [0, 16], .3); put(O, [15], .4); put(T, [29, 30, 31], .7)
out = out[:int(step * 32)]; out = np.tanh(out * 1.2); out *= .95 / abs(out).max()
with wave.open(os.path.join(os.path.dirname(__file__), "demo-loop.wav"), "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((out * 32767).astype("<i2").tobytes())
