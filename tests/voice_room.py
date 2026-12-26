#!/usr/bin/env python3
"""Hands-free with the real model: a computer voice in a room where a "film"
(other computer voices, talking all the time) plays along. When reely hears
its name, the film gets quieter, as it does on the TV. For GitHub.
    voice_room.py FOLDER [name to say=what it listens for=what's nearly it]..."""
import array, base64, json, os, random, subprocess, sys, wave
HELPER = os.path.join(os.path.dirname(__file__), "../deploy/reely-voice")
RATE, STEP = 16000, 3200
HARD = """Where were you last night? I waited for hours. Hey, really, you have to believe me. Do you really think that I would lie to you? Hey! Riley!
Come back here, right now. He really is the best pilot in the fleet. Hey, relax. They really don't care about us. Hey, are you ready?"""
SAY = [("pause", "pause"), ("open YouTube", "youtube|you tube"), ("play Blade Runner", "blade runner"), ("search for cooking pasta", "pasta"),
       ("back ten seconds", "back ten seconds"), ("volume up", "volume up"), ("go to standby", "standby"), ("what's the weather", "weather")]
real = open(os.path.join(os.path.dirname(__file__), "voice_real.py")).read()
exec(real[real.index("TITLES ="):real.index("SAY =")])


def voice(text, who):
    open("/tmp/v.txt", "w").write(text)
    subprocess.run(["flite", "-voice", who, "-f", "/tmp/v.txt", "-o", "/tmp/v.wav"], check=True)
    with wave.open("/tmp/v.wav") as w:
        rate, s = w.getframerate(), array.array("h", w.readframes(w.getnframes()))
    if rate != RATE:
        s = [s[int(i * rate / RATE)] for i in range(int(len(s) * RATE / rate))]
    loud = (sum(x * x for x in s) / len(s)) ** 0.5
    return [x / loud * 2500 for x in s]


def talk():
    """Ordinary prose: Debian's fortunes, by three voices in turn."""
    random.seed(3)
    bits = [b.strip() for f in ("literature", "people", "wisdom") for b in open("/usr/share/games/fortunes/" + f, errors="replace").read().split("\n%\n")]
    bits = [b for b in bits if 100 < len(b) < 500 and b.isascii()]
    random.shuffle(bits)
    return [x for i, who in enumerate(("rms", "awb", "kal16") * 2) for x in voice(" ".join(bits[i * 9:i * 9 + 9]), who)]


class Ears:
    def __init__(self, wake, nearly):
        env = dict(os.environ, REEL_VOICE_TELL="1", REEL_VOICE_WAKE=wake, REEL_VOICE_NEARLY=nearly)
        self.p = subprocess.Popen([sys.executable, "-I", HELPER, sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=env)
        self.p.stdout.readline()
        self.send(commands=COMMANDS, phrases=COMMANDS + TITLES)
        self.send(room=1, rate=RATE)

    def send(self, **o):
        self.p.stdin.write(json.dumps(o) + "\n"); self.p.stdin.flush()

    def run(self, said, level):
        """The sound, and the film softer from its name to the end of the command."""
        got, now, hushed = [], 0, False
        for at in range(0, len(said), STEP):
            f = level * (0.08 if hushed else 1)
            piece = array.array("h", [int(max(-32000, min(32000, x + f * film[(at + i + 5 * RATE) % len(film)]))) for i, x in enumerate(said[at:at + STEP])])
            self.send(sound=base64.b64encode(piece.tobytes()).decode())
            while True:
                o = json.loads(self.p.stdout.readline())
                if set(o) == {"at"}: break
                got.append((at / RATE, o))
                if "woke" in o: hushed = True
                if "heard" in o: hushed = False
        return got


film = talk()
hard = voice(HARD, "rms")
print("the film: %.0f s of talk" % (len(film) / RATE))
bad = False
for spec in sys.argv[2:] or [""]:
    say, wake, nearly = spec.split("=") if spec else ("hey reely", "hey really", r"\b(?:hey|hay|hate|hi|eh|a)\s+(?:really|reilly|riley|rarely|rally|rely|real|reeling)\b")
    for name, level in (("quiet", 0.0), ("film far softer than you", 0.15), ("film a third of you", 0.33), ("film half of you", 0.5), ("film nearly you", 0.8)):
        out, marks = [], []
        for i in range(16):                      # half in one breath, half after the "yes?"
            text, want = SAY[i // 2]
            said = voice(say, "slt") + [0.0] * RATE + voice(text, "slt") if i % 2 else voice(say + ", " + text, "slt")
            part = [0.0] * (3 * RATE) + said
            marks.append((len(out) / RATE, text, want))
            out += part + [0.0] * (13 * RATE - len(part))
        got = Ears(wake, nearly).run(out, level)
        heard, right, wrong = 0, 0, []
        for t, text, want in marks:
            mine = [(x, o) for x, o in got if t + 2.5 < x < t + 13]
            heard += any("woke" in o for _, o in mine)
            ok = any(any(w in o["text"] + "|" + o["free"] for w in want.split("|")) for _, o in mine if "heard" in o)
            right += ok
            if not ok: wrong.append((text, [o.get("tell") or o.get("text", "woke") for _, o in mine if "load" not in o]))
        loads = [o["load"] for _, o in got if "load" in o]
        print("%-12s %-26s its name %2d of 16, and right %2d of 16, load %.2f" % (say, name, heard, right, sum(loads) / len(loads)))
        print("       wrong:", wrong[:6])
        bad |= level < 0.2 and right < 11
    got = Ears(wake, nearly).run([0.0] * len(film), 1.0)
    print("%-12s %.1f minutes of only film: %d false alarms, checked %d times" % (say, len(film) / RATE / 60, sum("woke" in o for _, o in got), sum("tell" in o for _, o in got)), [o["tell"] for _, o in got if "tell" in o][:12])
    keep, film = film, hard
    got = Ears(wake, nearly).run([0.0] * len(hard), 1.0)
    film = keep
    print("%-12s the hard text: %d false alarms" % (say, sum("woke" in o for _, o in got)), [o["tell"] for _, o in got if "tell" in o])
sys.exit(1 if bad else 0)
