"""Minimal Flipper Zero RPC client: screenshots, button presses, app launch.

Usage (python -I flipper_rpc.py COM11 <cmd> ...):
  shot out.png                 save the current screen as PNG (4x scale)
  keys ok,down,down,back ...   press keys (short); 'long:ok' for a long press
  app <name-or-path> [args]    start an app (e.g. /ext/apps/Infrared/flipper_xremote.fap)
  exit                         back out (long BACK)
Several commands can be chained with ' -- '.
"""
import serial, struct, sys, time, zlib

KEYS = {"up": 0, "down": 1, "right": 2, "left": 3, "ok": 4, "back": 5}
PRESS, RELEASE, SHORT, LONG = 0, 1, 2, 3


def varint(n):
    out = b""
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out += bytes([b | 0x80])
        else:
            return out + bytes([b])


def field(num, wtype, payload):
    tag = varint((num << 3) | wtype)
    if wtype == 0:
        return tag + varint(payload)
    return tag + varint(len(payload)) + payload


def read_varint(buf, i):
    shift = val = 0
    while True:
        b = buf[i]
        i += 1
        val |= (b & 0x7F) << shift
        if not b & 0x80:
            return val, i
        shift += 7


def parse(buf):
    """Return {field_num: [values]} (bytes for len-delimited, int for varint)."""
    out, i = {}, 0
    while i < len(buf):
        key, i = read_varint(buf, i)
        num, wt = key >> 3, key & 7
        if wt == 0:
            v, i = read_varint(buf, i)
        elif wt == 2:
            ln, i = read_varint(buf, i)
            v = buf[i:i + ln]
            i += ln
        elif wt == 5:
            v = buf[i:i + 4]
            i += 4
        elif wt == 1:
            v = buf[i:i + 8]
            i += 8
        else:
            raise ValueError("wire type %d" % wt)
        out.setdefault(num, []).append(v)
    return out


class Rpc:
    def __init__(self, port):
        self.s = serial.Serial(port, 230400, timeout=0.2)
        self.cid = 0
        self.buf = b""
        self.s.write(b"\r")
        time.sleep(0.3)
        self.s.read_all()
        self.s.write(b"start_rpc_session\r")
        time.sleep(0.5)
        self.s.read_all()  # echo

    def send(self, content_field, content=b""):
        self.cid += 1
        msg = field(1, 0, self.cid) + field(content_field, 2, content)
        self.s.write(varint(len(msg)) + msg)
        return self.cid

    def recv(self, timeout=3.0):
        end = time.time() + timeout
        while time.time() < end:
            # try to decode one message from buffer
            if self.buf:
                try:
                    ln, i = read_varint(self.buf, 0)
                    if len(self.buf) >= i + ln:
                        m = parse(self.buf[i:i + ln])
                        self.buf = self.buf[i + ln:]
                        return m
                except IndexError:
                    pass
            self.buf += self.s.read(4096)
        return None

    def wait_status(self, cid, timeout=3.0):
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv(end - time.time())
            if m and m.get(1, [0])[0] == cid:
                return m.get(2, [0])[0]
        return None

    def key(self, name, kind=SHORT):
        k = KEYS[name]
        seq = [PRESS, kind, RELEASE]
        for t in seq:
            cid = self.send(23, field(1, 0, k) + field(2, 0, t))
            self.wait_status(cid)
        time.sleep(0.35)

    def app(self, name, args=""):
        c = field(1, 2, name.encode())
        if args:
            c += field(2, 2, args.encode())
        cid = self.send(16, c)
        st = self.wait_status(cid, 8)
        time.sleep(1.2)
        return st

    def frame(self):
        cid = self.send(20)
        data = None
        end = time.time() + 5
        while time.time() < end and data is None:
            m = self.recv(1)
            if m and 22 in m:
                data = parse(m[22][0]).get(1, [None])[0]
        self.send(21)
        time.sleep(0.3)
        self.s.read_all()
        self.buf = b""
        return data

    def close(self):
        try:
            self.send(19)
            time.sleep(0.2)
        finally:
            self.s.close()


def save_png(data, path, scale=4):
    W, H = 128, 64
    rows = []
    for y in range(H):
        row = []
        for x in range(W):
            on = data[x + (y // 8) * W] >> (y % 8) & 1
            px = (0, 0, 0) if on else (255, 140, 30)
            row.extend(px * scale)
        rows.extend([bytes(row)] * scale)
    raw = b"".join(b"\x00" + r for r in rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W * scale, H * scale, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def main():
    port, rest = sys.argv[1], sys.argv[2:]
    cmds, cur = [], []
    for a in rest:
        if a == "--":
            cmds.append(cur)
            cur = []
        else:
            cur.append(a)
    if cur:
        cmds.append(cur)
    r = Rpc(port)
    try:
        for c in cmds:
            if c[0] == "shot":
                d = r.frame()
                if not d:
                    print("no frame")
                    continue
                save_png(d, c[1])
                print("saved", c[1])
            elif c[0] == "keys":
                for k in c[1].split(","):
                    if k.startswith("long:"):
                        r.key(k[5:], LONG)
                    else:
                        r.key(k)
                print("keys", c[1])
            elif c[0] == "app":
                print("app status", r.app(c[1], c[2] if len(c) > 2 else ""))
            elif c[0] == "exit":
                r.key("back", LONG)
            elif c[0] == "sleep":
                time.sleep(float(c[1]))
    finally:
        r.close()


if __name__ == "__main__":
    main()
