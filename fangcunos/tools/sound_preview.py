"""
Render candidate FangCunOS sounds to WAV so they can be heard on a PC before flashing.

    python tools/sound_preview.py [out_dir]     (default: docs/sound_preview)

The device plays one square wave at a time through a small magnetic buzzer
(read_pico_buzzer_tone: 50 % duty, no volume control, no envelope). This script
renders the same thing: a 50 % square wave with hard note edges, then a gentle
low-pass (the buzzer cannot reproduce the sharpest harmonics). It is only an
approximation: a PC speaker has more bass and less of the buzzer's resonance.

Notes are (frequency in Hz, milliseconds); 0 Hz is a rest. "~" in the scores of
fc_sound_tunes.c means no gap: here a tone simply follows the previous one.
"""
import math
import os
import struct
import sys
import wave

RATE = 44100
AMP = 0.22          # comfortable PC listening level
LOWPASS_HZ = 4500   # rough buzzer roll-off

C4, D4, E4, F4, G4, A4, B4 = 262, 294, 330, 349, 392, 440, 494
C5, D5, E5, F5, G5, A5, B5 = 523, 587, 659, 698, 784, 880, 988
C6, E6, G6 = 1047, 1319, 1568

# Three styles, every cue short and low (about 350..800 Hz).
SETS = {
    "A_温和": {
        "desc": "两个音的上行 / 下行纯五度，像轻轻点头",
        "boot": [(C5, 110), (0, 50), (G5, 240)],
        "shutdown": [(G5, 110), (0, 50), (C5, 240)],
        "lock": [(E5, 50), (0, 30), (C5, 80)],
        "unlock": [(C5, 50), (0, 30), (E5, 80)],
        "notice": [(G5, 70)],
        "error": [(A4, 70), (0, 60), (A4, 70)],
        "battery_low": [(C5, 50), (0, 70), (C5, 50), (0, 70), (C5, 50)],
        "key": [(C5, 12)],
    },
    "B_平调": {
        "desc": "同一个音高，只用节奏区分，最克制",
        "boot": [(A4, 70), (0, 90), (A4, 200)],
        "shutdown": [(A4, 260)],
        "lock": [(A4, 60)],
        "unlock": [(A4, 40), (0, 50), (A4, 40)],
        "notice": [(D5, 60)],
        "error": [(F4, 150)],
        "battery_low": [(A4, 40), (0, 60), (A4, 40), (0, 60), (A4, 40)],
        "key": [(A4, 10)],
    },
    "C_低沉和弦": {
        "desc": "低音区快速连奏的三和弦，收在一个长音上",
        "boot": [(C5, 60), (E5, 60), (G5, 180)],
        "shutdown": [(G5, 60), (E5, 60), (C5, 180)],
        "lock": [(G4, 40), (C5, 80)],
        "unlock": [(C5, 40), (G5, 80)],
        "notice": [(E5, 60)],
        "error": [(G4, 120)],
        "battery_low": [(C5, 40), (0, 60), (C5, 40), (0, 60), (C5, 40)],
        "key": [(G4, 10)],
    },
}

def decay(hz, ms, window=10):
    """Fake fade-out for a buzzer with no volume control: in each `window` ms the
    tone is on for a shrinking share (10/10 .. 1/10), the rest is silence."""
    notes = []
    steps = max(1, ms // window)
    for k in range(steps):
        on = max(1, round(window * (1 - k / steps)))
        notes.append((hz, on))
        if window - on > 0:
            notes.append((0, window - on))
    return notes


def noise(ms, lo, hi, seed=7):
    """A short hiss: one 1 ms tone per step at a pseudo-random pitch in lo..hi."""
    notes = []
    x = seed
    for _ in range(ms):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        notes.append((lo + x % (hi - lo), 1))
    return notes


def click(bright, body):
    """A mechanical tick: 2 ms bright transient, then 3 ms body."""
    return [(bright, 2), (body, 3)]


# Round 2 (2026-12-18): error = A, battery = B, key = C5 523 Hz chosen; new
# variants for boot, shutdown, lock, unlock and notice.
CHOSEN = {
    "错误_A温和": [(A4, 70), (0, 60), (A4, 70)],
    "低电量_B平调": [(A4, 40), (0, 60), (A4, 40), (0, 60), (A4, 40)],
    "按键_C5_523Hz": [(C5, 12)],
}

ROUND2 = {
    "开机": {
        "1_点亮余音": ("C5 短音，再接 G5 慢慢变弱", [(C5, 90), (0, 40)] + decay(G5, 320)),
        "2_单钟": ("一个低沉的 C5，像轻敲一下钟", decay(C5, 450)),
        "3_三音升起": ("G4 C5 快速连上，落在变弱的 E5", [(G4, 60), (C5, 60)] + decay(E5, 320)),
    },
    "关机": {
        "1_收起余音": ("G5 短音，再接 C5 慢慢变弱", [(G5, 90), (0, 40)] + decay(C5, 320)),
        "2_单钟低": ("一个更低的 G4，慢慢变弱", decay(G4, 450)),
        "3_三音落下": ("E5 C5 快速连下，落在变弱的 G4", [(E5, 60), (C5, 60)] + decay(G4, 320)),
    },
    "锁屏": {
        "1_咔嚓": ("先一下清脆的咔，再一下低沉的嚓（锁舌落下）",
                 click(1800, 700) + [(0, 40)] + noise(18, 500, 1500, 11)),
        "2_沉闷一声": ("一下厚实的“哒”，像合上金属扣", [(1200, 3), (400, 7)]),
        "3_咔哒": ("两下咔哒，第二下更低更重", click(1800, 900) + [(0, 45)] + click(1200, 450)),
    },
    "解锁": {
        "1_咔嚓": ("先一下沙沙的嚓，再一下清脆的咔（锁舌弹开）",
                 noise(15, 900, 2400, 23) + [(0, 35)] + click(2000, 900)),
        "2_轻巧两声": ("两下轻巧的嗒嗒", click(2000, 1000) + [(0, 50)] + click(2000, 1000)),
        "3_咔哒上扬": ("两下咔哒，第二下更高更亮", click(1200, 450) + [(0, 45)] + click(1800, 900)),
    },
    "通知": {
        "1_单音余音": ("一个 E5，慢慢变弱", decay(E5, 220)),
        "2_两声轻点": ("G5 轻点两下，第二下变弱", [(G5, 50), (0, 60)] + decay(G5, 160)),
        "3_小三度": ("C5 接 E5，第二个音变弱", [(C5, 45)] + decay(E5, 170)),
    },
}

KEY_CLICKS = {
    "按键_G4_392Hz": [(G4, 10)],
    "按键_C5_523Hz": [(C5, 12)],
    "按键_G5_784Hz": [(G5, 10)],
    "按键_现在的_4000Hz": [(4000, 15)],
}

# For comparison: what the device plays now (2026-12-16 version, octave 6..7).
CURRENT = {
    "现在的开机曲": [(1047, 80), (1319, 80), (1568, 80), (2093, 180), (1568, 50), (2093, 50), (2637, 50),
                (1568, 50), (2093, 50), (2637, 50), (2093, 380)],
}

CUE_NAMES = {
    "boot": "开机", "shutdown": "关机", "lock": "锁屏", "unlock": "解锁", "notice": "通知",
    "error": "错误", "battery_low": "低电量", "key": "按键",
}


def render(notes):
    out = []
    alpha = 1.0 - math.exp(-2.0 * math.pi * LOWPASS_HZ / RATE)
    y1 = y2 = 0.0
    for hz, ms in notes:
        n = int(RATE * ms / 1000)
        for i in range(n):
            if hz > 0:
                phase = (i * hz / RATE) % 1.0
                x = AMP if phase < 0.5 else -AMP
            else:
                x = 0.0
            y1 += alpha * (x - y1)
            y2 += alpha * (y1 - y2)  # two poles
            out.append(y2)
    out.extend([0.0] * int(RATE * 0.25))  # a little silence after
    return out


def write_wav(path, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32767)) for s in samples))


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "docs", "sound_preview")
    os.makedirs(out_dir, exist_ok=True)
    rows = []
    for set_name, cues in SETS.items():
        cells = []
        for cue, label in CUE_NAMES.items():
            fname = f"{set_name}_{cue}.wav"
            write_wav(os.path.join(out_dir, fname), render(cues[cue]))
            cells.append((label, fname))
        rows.append((set_name, cues["desc"], cells))
    extra = []
    for name, notes in list(KEY_CLICKS.items()) + list(CURRENT.items()):
        fname = f"{name}.wav"
        write_wav(os.path.join(out_dir, fname), render(notes))
        extra.append((name, fname))

    html = ["<!doctype html><meta charset='utf-8'><title>FangCunOS 提示音试听</title>",
            "<style>body{font-family:system-ui,'Microsoft YaHei';margin:24px;max-width:980px}"
            "table{border-collapse:collapse;margin:12px 0 28px}td,th{border:1px solid #ccc;padding:6px 8px;"
            "text-align:center;font-size:14px}audio{width:150px;height:32px}h2{margin-bottom:4px}"
            ".d{color:#666;margin:0 0 6px}</style>",
            "<h1>FangCunOS 提示音试听</h1>",
            "<p>模拟设备的蜂鸣器：50% 方波、音头音尾生硬、高频略衰减。电脑音箱的低音比蜂鸣器足，"
            "所以真机上会更“薄”一点，选定后再上机确认。</p>"]
    for set_name, desc, cells in rows:
        html.append(f"<h2>{set_name}</h2><p class='d'>{desc}</p><table><tr>")
        html.extend(f"<th>{label}</th>" for label, _ in cells)
        html.append("</tr><tr>")
        html.extend(f"<td><audio controls preload='auto' src='{f}'></audio></td>" for _, f in cells)
        html.append("</tr></table>")
    html.append("<h2>按键音单独比较</h2><table><tr>")
    html.extend(f"<th>{n}</th>" for n, _ in extra)
    html.append("</tr><tr>")
    html.extend(f"<td><audio controls preload='auto' src='{f}'></audio></td>" for _, f in extra)
    html.append("</tr></table>")
    with open(os.path.join(out_dir, "index.html"), "w", encoding="utf-8") as f:
        f.write("\n".join(html))
    print(f"wrote {len(rows) * len(CUE_NAMES) + len(extra)} wav files and index.html to {out_dir}")
    round2(out_dir)


def round2(out_dir):
    html = ["<!doctype html><meta charset='utf-8'><title>FangCunOS 提示音试听 · 第二轮</title>",
            "<style>body{font-family:system-ui,'Microsoft YaHei';margin:24px;max-width:1000px}"
            "table{border-collapse:collapse;margin:8px 0 24px}td,th{border:1px solid #ccc;padding:6px 8px;"
            "font-size:14px;vertical-align:top}audio{width:170px;height:32px}.d{color:#555;font-size:13px;"
            "max-width:200px}</style>",
            "<h1>FangCunOS 提示音试听 · 第二轮</h1>",
            "<p>模拟设备的蜂鸣器：50% 方波，没有音量控制。“慢慢变弱”是把音切成 10 毫秒一格、发声比例逐格减少"
            "（设备上同样能做到）。电脑音箱低音更足，真机会更“薄”。</p>",
            "<h2>已选定</h2><table><tr>"]
    for name, notes in CHOSEN.items():
        f = f"r2_{name}.wav"
        write_wav(os.path.join(out_dir, f), render(notes))
        html.append(f"<td><b>{name}</b><br><audio controls preload='auto' src='{f}'></audio></td>")
    html.append("</tr></table>")
    count = len(CHOSEN)
    for cat, variants in ROUND2.items():
        html.append(f"<h2>{cat}</h2><table><tr>")
        for vname, (desc, notes) in variants.items():
            f = f"r2_{cat}_{vname}.wav"
            write_wav(os.path.join(out_dir, f), render(notes))
            ms = sum(n[1] for n in notes)
            html.append(f"<td><b>{vname}</b>（{ms} 毫秒）<br><audio controls preload='auto' src='{f}'></audio>"
                        f"<div class='d'>{desc}</div></td>")
            count += 1
        html.append("</tr></table>")
    with open(os.path.join(out_dir, "round2.html"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(html))
    print(f"round 2: wrote {count} wav files and round2.html")


if __name__ == "__main__":
    main()
