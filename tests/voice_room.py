#!/usr/bin/env python3
"""Hands-free with the real model: a computer voice in a room where a "film"
(other computer voices, talking all the time) plays along. For GitHub.
    voice_room.py FOLDER"""
import array, base64, json, os, subprocess, sys, threading, time, wave
HELPER = os.path.join(os.path.dirname(__file__), "../deploy/reely-voice")
RATE = 16000
FILM = """Where were you last night? I waited for hours. Hey, really, you have to believe me, there was nothing I could do. The train was late and
the bridge was closed. That's what you always say. Do you really think that I would lie to you about this? Hey! Riley! Come back here, right now.
He really is the best pilot in the fleet, captain, but we can't open the doors until the pressure is back. Stop it, all of you. I need to find my
daughter before midnight. Hey, relax. They early on knew that something was wrong with the water. She rarely goes out in the winter. We could
play the music a little louder, nobody will hear us up here in the hills. Is he really going to jump? Hey, are you ready? Search the house,
and then search the garden. I have been a detective for thirty years and I have never seen anything like it. They really don't care about us.
Put the gun down and step away from the window. Hey, listen to me. It's really simple. You take the money, you go home, and you forget my name."""
SAY = [("pause", "pause"), ("open YouTube", "youtube|you tube"), ("play Blade Runner", "blade runner"), ("search for cooking pasta", "pasta"),
       ("back ten seconds", "back ten seconds"), ("volume up", "volume up"), ("go to standby", "standby"), ("what's the weather", "weather")]
from_real = open(os.path.join(os.path.dirname(__file__), "voice_real.py")).read()
exec(from_real[from_real.index("TITLES ="):from_real.index("SAY =")])


def voice(text, who):
    subprocess.run(["flite", "-voice", who, "-t", text, "-o", "/tmp/v.wav"], check=True)
    with wave.open("/tmp/v.wav") as w:
        rate, s = w.getframerate(), array.array("h", w.readframes(w.getnframes()))
    s = [s[int(i * rate / RATE)] for i in range(int(len(s) * RATE / rate))] if rate != RATE else list(s)
    loud = (sum(x * x for x in s) / len(s)) ** 0.5
    return [x / loud * 2500 for x in s]


film = [x for who in ("rms", "awb", "kal16") for x in voice(FILM, who)]
print("the film: %.0f s of talk" % (len(film) / RATE))
bad = 0
for name, level in (("quiet room", 0.0), ("film, you're much louder", 0.18), ("film, you're twice as loud", 0.5), ("film as loud as you", 1.0)):
    # Every 12 s somebody says something, and the film goes on.
    out, marks = [], []
    for i in range(16):
        text, want = SAY[i % len(SAY)]
        gap = [0.0] * (RATE // 2 if i % 2 else 0)            # half of them wait for the "yes?"
        said = voice("hey reely", "slt") + [0.0] * (RATE if i % 2 else 0) + gap + voice(text, "slt") if i % 2 else voice("hey reely, " + text, "slt")
        part = [0.0] * (3 * RATE) + said
        part += [0.0] * (12 * RATE - len(part))
        marks.append((len(out) / RATE, text, want))
        out += part
    if level:
        out = [x + level * film[(i + 5 * RATE) % len(film)] for i, x in enumerate(out)]
        # The film goes on by itself: nobody says anything to it any more.
        out += [level * x for x in film]
    sound = array.array("h", [int(max(-32000, min(32000, x))) for x in out]).tobytes()
    env = dict(os.environ, REEL_VOICE_TELL="1")
    p = subprocess.Popen([sys.executable, "-I", HELPER, sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=env)
    p.stdout.readline()
    got, where = [], [0.0]

    def read():
        for line in p.stdout:
            got.append((where[0], json.loads(line)))

    r = threading.Thread(target=read); r.start()
    send = lambda **o: (p.stdin.write(json.dumps(o) + "\n"), p.stdin.flush())
    send(commands=COMMANDS, phrases=COMMANDS + TITLES); send(room=1, rate=RATE)
    began, step = time.time(), RATE // 5 * 2
    for at in range(0, len(sound), step):
        send(sound=base64.b64encode(sound[at:at + step]).decode())
        where[0] = at / 2 / RATE
        time.sleep(0.01)
    p.stdin.close(); r.join()
    loads = [o["load"] for _, o in got if "load" in o]
    woke = [t for t, o in got if "woke" in o]
    done = [(t, o["text"] + "|" + o["free"]) for t, o in got if "heard" in o]
    heard = right = 0
    for t, text, want in marks:
        w = [x for x in woke if t + 2 < x < t + 11.5]
        d = [x for x in done if t + 2 < x[0] < t + 14]
        heard += bool(w)
        ok = any(any(x in y for x in want.split("|")) for _, y in d)
        right += ok
        if not ok: print("   ✗ %-28s woke: %-5s %s" % (text, bool(w), [y for _, y in d]))
    alone = len([t for t in woke if t > 16 * 12]) if level else 0
    minutes = len(film) / RATE / 60 if level else 0
    print("%-28s heard its name %d of 16, did it right %d of 16, false alarms %d in %.1f minutes of film, load %.2f" % (name, heard, right, len(woke) - heard, len(sound) / 2 / RATE / 60, sum(loads) / max(1, len(loads))))
    print("     checks:", [(o["at"], o["tell"]) for _, o in got if "tell" in o])
    if name in ("quiet room", "film, you're much louder"): bad += heard < 13
sys.exit(1 if bad else 0)
