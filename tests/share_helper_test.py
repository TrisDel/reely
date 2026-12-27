#!/usr/bin/env python3
"""The shared-folder helper (deploy/reely-share-helper), with a stand-in
systemctl: what it writes, what it refuses, and that a password never shows."""
import json
import os
import subprocess
import sys
import tempfile

HELPER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "deploy", "reely-share-helper")


def main():
    d = tempfile.mkdtemp()
    state, units = os.path.join(d, "state"), os.path.join(d, "units")
    os.makedirs(os.path.join(state, "inbox"))
    os.makedirs(units)
    fake = os.path.join(d, "systemctl")
    with open(fake, "w") as f:
        f.write("#!/bin/sh\necho \"$@\" >> %s/calls\n[ \"$1\" = start ] && [ -f %s/fail ] && exit 1\nexit 0\n" % (d, d))
    os.chmod(fake, 0o755)
    env = dict(os.environ, REEL_SHARE_STATE=state, REEL_SHARE_UNITS=units, REEL_SHARE_CREDENTIALS=os.path.join(d, "cred"),
               REEL_SHARE_USER=os.environ.get("USER") or "root", REEL_SYSTEMCTL=fake, PATH=d + ":" + os.environ["PATH"])
    import pwd
    env["REEL_SHARE_USER"] = pwd.getpwuid(os.getuid()).pw_name

    def ask(request):
        with open(os.path.join(state, "inbox", "request"), "w") as f:
            f.write(json.dumps(request))
        subprocess.run([sys.executable, HELPER], env=env, check=True)
        assert not os.path.exists(os.path.join(state, "inbox", "request")), "the request stays"
        return json.load(open(os.path.join(state, "status.json")))

    s = ask({"id": "a1", "action": "connect", "share": "\\\\nas\\Family\\Photos", "user": "sam", "password": "s3cret"})
    assert s == {"id": "a1", "state": "connected", "share": "//nas/Family/Photos", "message": ""}, s
    mount = open(os.path.join(units, "var-lib-reely\\x2dshare-folder.mount")).read()
    assert "What=//nas/Family/Photos" in mount and "ro," in mount and "s3cret" not in mount, mount
    assert oct(os.stat(os.path.join(d, "cred")).st_mode & 0o777) == "0o600"
    assert "password=s3cret" in open(os.path.join(d, "cred")).read()
    assert "s3cret" not in open(os.path.join(state, "status.json")).read()
    assert "enable var-lib-reely\\x2dshare-folder.automount" in open(os.path.join(d, "calls")).read()

    for bad in ["nas", "//nas/../etc", "//na s/x", "//nas/Fam/../../x", "http://nas/x", "//nas/x\ny"]:
        s = ask({"id": "b", "action": "connect", "share": bad, "user": "", "password": ""})
        assert s["state"] == "failed", (bad, s)
    s = ask({"id": "c", "action": "connect", "share": "//nas/Family", "user": "sam", "password": "x\nusername=root"})
    assert s["state"] == "failed", s

    open(os.path.join(d, "fail"), "w").close()
    s = ask({"id": "d", "action": "connect", "share": "nas.local/Family", "user": "sam", "password": "wrong"})
    assert s["state"] == "failed" and s["message"], s
    os.remove(os.path.join(d, "fail"))

    s = ask({"id": "e", "action": "forget"})
    assert s["state"] == "forgotten", s
    assert not os.path.exists(os.path.join(d, "cred")) and not os.listdir(units)
    with open(os.path.join(state, "inbox", "request"), "w") as f:
        f.write(json.dumps({"id": "no good id!", "action": "forget"}))
    assert subprocess.run([sys.executable, HELPER], env=env).returncode == 1
    assert json.load(open(os.path.join(state, "status.json")))["id"] == "e"          # not even answered
    print("share helper: fine")


if __name__ == "__main__":
    main()
