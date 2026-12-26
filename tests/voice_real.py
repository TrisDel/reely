#!/usr/bin/env python3
"""Real speech, the real model: for GitHub (.github/workflows/voice.yml).
A computer voice says what somebody could say; reely-voice has to understand.
    voice_real.py FOLDER"""
import base64, json, random, subprocess, sys, time, wave, os
HELPER = os.path.join(os.path.dirname(__file__), "../deploy/reely-voice")
TITLES = ["blade runner", "the matrix", "breaking bad", "the lord of the rings", "inception", "back to the future", "toy story", "the godfather",
          "interstellar", "game of thrones", "the office", "jurassic park", "alien", "gladiator", "the lion king", "twelve angry men"]
COMMANDS = ["pause", "play", "stop", "resume", "home", "go home", "back", "go back", "settings", "volume up", "volume down", "mute", "louder", "quieter",
            "go to standby", "standby", "good night", "sleep timer", "one hour", "two hours", "thirty minutes", "half an hour", "next", "previous",
            "back ten seconds", "forward thirty seconds", "open", "go to", "youtube", "you tube", "music", "weather", "games", "what's the weather",
            "search for", "search", "find", "for", "look for", "watch", "play", "on",
            "the next episode of", "next episode of", "the latest episode of", "the first episode of", "season", "episode", "of", "from the beginning", "continue", "continue watching",
            "please", "can you", "i want to watch", "next episode", "the next episode", "play the next episode", "start over", "subtitles on", "subtitles off", "turn on the subtitles",
            "what's playing", "what time is it", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "twenty"]
SAY = [("play the next episode of Breaking Bad", "the next episode of breaking bad"), ("play Breaking Bad season two episode five", "breaking bad season two episode five|breaking bad season to episode five"),
       ("continue watching the office", "continue watching the office"), ("next episode", "next episode"), ("I want to watch Blade Runner", "want to watch blade runner"),
       ("can you play the matrix please", "play the matrix"), ("turn on the subtitles", "turn on the subtitles"), ("subtitles off", "subtitles off"), ("start over", "start over"),
       ("play the latest episode of the office", "latest episode of the office"), ("what time is it", "what time is it"),
       ("pause", "pause"), ("play", "play"), ("stop", "stop"), ("resume", "resume"), ("home", "home"), ("go back", "back"), ("mute", "mute"), ("louder", "louder"),
       ("play alien", "play alien"), ("play the office", "play the office"), ("play Gladiator", "play gladiator"), ("play the lion king", "play the lion king"),
       ("play Inception", "play inception"), ("play twelve angry men", "twelve angry men"), ("Open YouTube.", "youtube|you tube"), ("go to standby", "standby"), ("back ten seconds", "back ten seconds"), ("volume up", "volume up"),
       ("sleep timer one hour", "one hour"), ("what's the weather?", "weather"), ("play Blade Runner", "blade runner"), ("play the lord of the rings", "lord of the rings"),
       ("watch Breaking Bad", "breaking bad"), ("search for the matrix", "matrix"), ("search YouTube for night trains", "night train"),
       ("search for cooking pasta with garlic", "pasta"), ("the dog walked to the shop yesterday", "")]
if "--many" in sys.argv:          # a big library: 3000 titles more, of real words
    words = [w.strip() for w in open("/usr/share/dict/words") if w.strip().isalpha() and w.islower() and 3 < len(w) < 10]
    random.seed(7)
    some = random.sample(words, 5000)
    TITLES += [" ".join(random.sample(some, random.choice((1, 2, 2, 3, 4)))) for _ in range(3000)]
p = subprocess.Popen([sys.executable, "-I", HELPER, sys.argv[1]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
send = lambda **o: (p.stdin.write(json.dumps(o) + "\n"), p.stdin.flush())
t = time.time(); print(p.stdout.readline().strip(), "loading: %.2f s" % (time.time() - t))
t = time.time(); send(commands=COMMANDS, phrases=COMMANDS + TITLES); send(start=99, rate=16000); send(stop=99); p.stdout.readline()
print("%d titles learned in %.2f s" % (len(TITLES), time.time() - t))
good = 0
for n, (text, want) in enumerate(SAY):
    subprocess.run(["flite", "-voice", os.environ.get("VOICE", "slt"), "-t", text, "-o", "/tmp/said.wav"], check=True)
    with wave.open("/tmp/said.wav") as w:
        rate, sound = w.getframerate(), w.readframes(w.getnframes())
    sound += b"\0\0" * (rate // 3)
    t = time.time(); send(start=n, rate=rate)
    for at in range(0, len(sound), rate // 2): send(sound=base64.b64encode(sound[at:at + rate // 2]).decode())
    send(stop=n)
    r = json.loads(p.stdout.readline()); took = time.time() - t
    ok = any(x in r["text"] + "|" + r["free"] for x in want.split("|")) if want else "[unk]" in r["text"]
    good += ok
    print("%s %-40s only phrases: %-34s every word: %-38s %.1f s of speech, %.2f s in all, %d ms after it" % ("✓" if ok else "✗", text, r["text"], r["free"], len(sound) / 2 / rate, took, r["ms"]))
with open("/proc/%d/status" % p.pid) as f: print([l.strip() for l in f if "VmHWM" in l])
print("%d of %d" % (good, len(SAY)))
sys.exit(0 if good >= len(SAY) - 3 else 1)
