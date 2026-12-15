#!/usr/bin/python3
"""运行 /usr/bin/python3 tests/coop/clipboard_x11.py build-rel/bin [截图.png]。
依赖 Xvfb、xdotool、xclip 和 Pillow，使用两个独立的 X11 桌面。
"""
import io
import os
from pathlib import Path
import socket
import subprocess as sp
import sys
import tempfile
import time
from contextlib import ExitStack

from PIL import Image, ImageChops

def launch(*args, env=None, stdout=sp.DEVNULL):
    proc = sp.Popen(args, env=env, stdout=stdout)

    def stop():
        proc.terminate()
        try:
            proc.wait(timeout=2)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait()

    stack.callback(stop)
    return proc

def desktop():
    server = launch("Xvfb", "-displayfd", "1", "-nolisten", "tcp", stdout=sp.PIPE)
    display = int(server.stdout.readline())
    return dict(os.environ, DISPLAY=f":{display}")

def wait_for(check):
    for _ in range(100):
        if check():
            return
        time.sleep(0.05)
    raise TimeoutError("Clipboard sync timed out")

def transfer(src, dst, key, mime, path):
    launch("xclip", "-quiet", "-selection", "clipboard", "-t", mime, "-i", path, env=src)
    wait_for(lambda: mime.encode() in read(src, "TARGETS").splitlines())
    sp.run(["xdotool", "key", key], env=left, check=True)
    wait_for(lambda: mime.encode() in read(dst, "TARGETS").splitlines())

def read(env, mime):
    return sp.run(["xclip", "-selection", "clipboard", "-o", "-t", mime],
                  env=env, stdout=sp.PIPE, stderr=sp.DEVNULL, timeout=4).stdout


with ExitStack() as stack:
    binaries = Path(sys.argv[1])
    tmp = Path(stack.enter_context(tempfile.TemporaryDirectory()))
    left, right = desktop(), desktop()
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        address = "127.0.0.1:%d" % sock.getsockname()[1]
    config = tmp / "barrier.conf"
    config.write_text("""section: screens
 left:
 right:
end
section: options
 clipboardSharing = true
 keystroke(F8) = switchToScreen(right)
 keystroke(F9) = switchToScreen(left)
end
""")
    flags = ["-f", "--no-tray", "--disable-crypto", "-n"]
    log = tmp / "server.log"
    output = stack.enter_context(log.open("wb"))
    launch(binaries / "barriers", *flags, "left", "-a", address, "-c", config,
           env=left, stdout=output)
    wait_for(lambda: b"waiting for clients" in log.read_bytes())
    launch(binaries / "barrierc", *flags, "right", address, env=right)
    wait_for(lambda: b'client "right" has connected' in log.read_bytes())

    image = Image.open(sys.argv[2]).convert("RGB") if len(sys.argv) > 2 else Image.new("RGB", (607, 80), "orange")
    large = Image.frombytes("RGB", (951, 600), os.urandom(951 * 600 * 3))
    for original in (image, large):
        original.save(tmp / "source.png")
        transfer(left, right, "F8", "image/png", tmp / "source.png")
        targets = read(right, "TARGETS").splitlines()
        assert b"text/html" not in targets and b"UTF8_STRING" not in targets
        for fmt in ("PNG", "BMP", "JPEG"):
            result = Image.open(io.BytesIO(read(right, "image/" + fmt.lower())))
            result.load()
            assert result.format == fmt and result.size == original.size
            if fmt != "JPEG":
                assert ImageChops.difference(original, result.convert("RGB")).getbbox() is None
        message = "剪贴板同步 abc".encode()
        (tmp / "message").write_bytes(message)
        transfer(right, left, "F9", "UTF8_STRING", tmp / "message")
        assert read(left, "UTF8_STRING") == message
        print("PASS", original.size)
