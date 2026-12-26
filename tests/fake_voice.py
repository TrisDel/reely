#!/usr/bin/env python3
"""Stands in for reely-voice: what's "said" is the text itself, as the sound."""
import base64, json, os, sys, time
if sys.argv[1] == "--install":
    if os.environ.get("REEL_FAKE_VOICE") == "broken":
        print(json.dumps({"error": "no internet"})); sys.exit(1)
    os.makedirs(sys.argv[2], exist_ok=True)
    for p in (10, 60, 100):
        print(json.dumps({"percent": p}), flush=True); time.sleep(float(os.environ.get("REEL_FAKE_SLOW", "0.02")))
    open(sys.argv[2] + "/libvosk.so", "w").close()
    sys.exit()
known, said = set(), b""
print(json.dumps({"ready": True}), flush=True)
for line in sys.stdin:
    o = json.loads(line)
    if "phrases" in o: known = {w for p in o["phrases"] for w in p.split()}
    elif "start" in o: said = b""
    elif "sound" in o: said += base64.b64decode(o["sound"])
    elif "stop" in o:
        text = said.decode().lower()
        if text == "crash": sys.exit(3)
        heard = " ".join(w if w in known else "[unk]" for w in text.split())
        free = text if "[unk]" in heard or heard.split()[:1] in (["search"], ["find"], ["look"]) else ""
        print(json.dumps({"heard": o["stop"], "text": heard, "free": free, "ms": 5}), flush=True)
