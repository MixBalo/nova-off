#!/usr/bin/env python3
"""Check that the anti-Nova theme is active in a profile.

Usage:
  python3 tests/verify-theme.py /path/to/firefox/install /path/to/profile
"""

import json
import os
import socket
import subprocess
import sys
import time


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
    if len(sys.argv) != 3:
        print(__doc__)
        return 2

    install = os.path.abspath(sys.argv[1])
    profile = os.path.abspath(sys.argv[2])
    firefox = os.path.join(install, "firefox")
    if not os.path.isfile(firefox):
        print(f"Firefox binary not found: {firefox}", file=sys.stderr)
        return 2
    if not os.path.isdir(profile):
        print(f"Profile not found: {profile}", file=sys.stderr)
        return 2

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
        const root = document.documentElement;
        const cs = getComputedStyle(root);
        return {
          version: Services.appinfo.version,
          prefNova: Services.prefs.getBoolPref("browser.nova.enabled", null),
          tabRadius: cs.getPropertyValue("--tab-border-radius").trim(),
          buttonRadius: cs.getPropertyValue("--button-border-radius").trim()
        };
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
        print(json.dumps(recv(sock), indent=2))
    finally:
        if sock:
            sock.close()
        proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
