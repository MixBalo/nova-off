#!/usr/bin/env python3
"""Verify the Nova AutoConfig against a Firefox install.

Usage:
  python3 tests/verify-autoconfig.py /path/to/firefox/install [config.js]

The script launches Firefox headlessly with Marionette, reads the Nova prefs
from chrome context, and prints them. It does not touch any real profile.
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOOT = os.path.join(ROOT, "autoconfig", "autoconfig.js")
DEFAULT_CFG = os.path.join(ROOT, "autoconfig", "mozilla.cfg")


def recv(sock):
    length = b""
    while True:
        b = sock.recv(1)
        if b == b":":
            break
        if not b:
            raise EOFError
        length += b
    remaining = int(length)
    buf = b""
    while remaining:
        chunk = sock.recv(remaining)
        if not chunk:
            raise EOFError
        buf += chunk
        remaining -= len(chunk)
    return json.loads(buf)


def send(sock, obj):
    data = json.dumps(obj).encode()
    sock.sendall(str(len(data)).encode() + b":" + data)


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        return 2

    install = os.path.abspath(sys.argv[1])
    cfg_path = os.path.abspath(sys.argv[2]) if len(sys.argv) == 3 else DEFAULT_CFG
    firefox = os.path.join(install, "firefox")
    pref_dir = os.path.join(install, "defaults", "pref")
    if not os.path.isfile(firefox):
        print(f"Firefox binary not found: {firefox}", file=sys.stderr)
        return 2

    os.makedirs(pref_dir, exist_ok=True)
    shutil.copy2(BOOT, os.path.join(pref_dir, "autoconfig.js"))
    shutil.copy2(cfg_path, os.path.join(install, "mozilla.cfg"))

    profile = tempfile.mkdtemp(prefix="nova-off-verify-")
    proc = subprocess.Popen(
        [
            firefox,
            "--headless",
            "--no-remote",
            "--new-instance",
            "--profile",
            profile,
            "--marionette",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        env={**os.environ, "MOZ_REMOTE_ALLOW_SYSTEM_ACCESS": "1"},
    )
    sock = None
    try:
        for _ in range(240):
            try:
                sock = socket.create_connection(("127.0.0.1", 2828), timeout=1)
                break
            except OSError:
                time.sleep(0.25)
        else:
            raise RuntimeError("Marionette did not open port 2828")

        sock.settimeout(30)
        recv(sock)
        send(sock, [0, 1, "WebDriver:NewSession", {}])
        recv(sock)
        send(sock, [0, 2, "Marionette:SetContext", {"value": "chrome"}])
        recv(sock)

        script = """
        const names = [
          "browser.nova.enabled",
          "browser.newtabpage.activity-stream.nova.enabled",
          "browser.settings-redesign.enabled",
          "browser.aboutaddons.novaThemesPickerEnabled",
          "pdfjs.enableNova"
        ];
        const result = {};
        for (const name of names) {
          const type = Services.prefs.getPrefType(name);
          result[name] = {
            type,
            value: type ? Services.prefs.getBoolPref(name, null) : null,
            locked: Services.prefs.prefIsLocked(name),
            user: Services.prefs.prefHasUserValue(name)
          };
        }
        return { version: Services.appinfo.version, prefs: result };
        """
        send(
            sock,
            [
                0,
                3,
                "WebDriver:ExecuteScript",
                {"script": script, "args": [], "sandbox": "system"},
            ],
        )
        result = recv(sock)
        print(json.dumps(result, indent=2))
    finally:
        if sock:
            sock.close()
        proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        shutil.rmtree(profile, ignore_errors=True)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
