"""Capture de la seule fenetre du jeu (PrintWindow, PW_RENDERFULLCONTENT) : ni le bureau ni les autres fenetres.
Usage : py tools/latency/window_capture.py <sortie.png> [nombre] [intervalle_s] [--sheet]
  plusieurs captures : <sortie>_000.png, _001.png...
La fenetre est cherchee par processus (TopGearOverdriveRecomp.exe) ; le contenu vient de la fenetre elle-meme, meme
si une autre fenetre la recouvre.
"""
import ctypes
import ctypes.wintypes as wt
import os
import struct
import subprocess
import sys
import time
import zlib

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32
user32.SetProcessDPIAware()


def game_pids():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq TopGearOverdriveRecomp.exe", "/FO", "CSV", "/NH"],
                         capture_output=True, text=True).stdout
    return {int(line.split('","')[1]) for line in out.splitlines() if line.startswith('"TopGear')}


def game_window():
    pids = game_pids()
    found = []

    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb(hwnd, _):
        pid = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        if pid.value in pids and user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            buf = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(hwnd, buf, n + 1)
            if "Top Gear" in buf.value:
                found.append(hwnd)
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def png(path, w, h, bgra):
    raw = bytearray()
    stride = w * 4
    for y in range(h):
        raw.append(0)
        row = bgra[y * stride:(y + 1) * stride]
        rgb = bytearray(w * 3)
        rgb[0::3] = row[2::4]
        rgb[1::3] = row[1::4]
        rgb[2::3] = row[0::4]
        raw += rgb

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b""))


def capture(hwnd, path, max_width=960):
    img = grab(hwnd, max_width)
    if img is None:
        return False
    png(path, *img)
    return True


def grab(hwnd, max_width):
    r = wt.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    w, h = r.right, r.bottom
    if w <= 0 or h <= 0:
        return None
    wdc = user32.GetDC(hwnd)
    mdc = gdi32.CreateCompatibleDC(wdc)
    bmp = gdi32.CreateCompatibleBitmap(wdc, w, h)
    gdi32.SelectObject(mdc, bmp)
    ok = user32.PrintWindow(hwnd, mdc, 1 | 2)  # PW_CLIENTONLY | PW_RENDERFULLCONTENT
    # Reduction (moins de pixels a lire) : StretchBlt vers un second bitmap.
    scale = max(1, (w + max_width - 1) // max_width)
    ow, oh = w // scale, h // scale
    sdc = gdi32.CreateCompatibleDC(wdc)
    sbmp = gdi32.CreateCompatibleBitmap(wdc, ow, oh)
    gdi32.SelectObject(sdc, sbmp)
    gdi32.SetStretchBltMode(sdc, 4)  # HALFTONE
    gdi32.StretchBlt(sdc, 0, 0, ow, oh, mdc, 0, 0, w, h, 0x00CC0020)

    class BIH(ctypes.Structure):
        _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                    ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                    ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD),
                    ("biClrImportant", wt.DWORD)]

    bih = BIH(ctypes.sizeof(BIH), ow, -oh, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(ow * oh * 4)
    gdi32.GetDIBits(sdc, sbmp, 0, oh, buf, ctypes.byref(bih), 0)
    for o in (sbmp, bmp):
        gdi32.DeleteObject(o)
    gdi32.DeleteDC(sdc)
    gdi32.DeleteDC(mdc)
    user32.ReleaseDC(hwnd, wdc)
    return (ow, oh, buf.raw) if ok else None


def sheet(hwnd, path, count, gap, columns=4, width=320):
    # Planche : count captures reduites, en grille (lecture rapide d'une transition).
    imgs = []
    for i in range(count):
        img = grab(hwnd, width)
        if img is None:
            return False
        imgs.append(img)
        if i + 1 < count:
            time.sleep(gap)
    w = min(i[0] for i in imgs)
    h = min(i[1] for i in imgs)
    rows = (len(imgs) + columns - 1) // columns
    W, H = w * columns + 2 * (columns - 1), h * rows + 2 * (rows - 1)
    out = bytearray(W * H * 4)
    for k, (iw, ih, data) in enumerate(imgs):
        ox, oy = (k % columns) * (w + 2), (k // columns) * (h + 2)
        for y in range(h):
            src = data[y * iw * 4:(y * iw + w) * 4]
            d = ((oy + y) * W + ox) * 4
            out[d:d + w * 4] = src
    png(path, W, H, bytes(out))
    return True


def main():
    argv = [a for a in sys.argv if a != "--sheet"]
    out = argv[1]
    count = int(argv[2]) if len(argv) > 2 else 1
    gap = float(argv[3]) if len(argv) > 3 else 0.1
    as_sheet = "--sheet" in sys.argv
    hwnd = game_window()
    if hwnd is None:
        print("fenetre du jeu introuvable")
        return 1
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    base = out[:-4] if out.endswith(".png") else out
    if as_sheet:
        print("ok" if sheet(hwnd, out, count, gap) else "echec")
        return 0
    for i in range(count):
        path = out if count == 1 else f"{base}_{i:03d}.png"
        if not capture(hwnd, path):
            print("PrintWindow a echoue")
            return 1
        if i + 1 < count:
            time.sleep(gap)
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
