#!/usr/bin/env python3
"""
mock_pool.py - a small stratum v1 pool for testing bsty-miner end to end.

Shares are validated exactly like a real pool: the header is rebuilt the
NOMP way (serialize big-endian fields, then reverse the whole buffer) from
the job and the submitted extranonce2/ntime/nonce, and hashed with the
GlobalBoost-Y wallet's own yescrypt code (loaded through ctypes from
build/libwallet_yescrypt.so). Nothing here reuses the miner's C code.

Usage:
  python3 tests/mock_pool.py --port 3333 --diff 0.05 --duration 90 \
      [--reconnect-after 5] [--summary out.json]
"""
import argparse, asyncio, ctypes, hashlib, json, os, random, struct, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
LIB = os.path.join(HERE, "..", "build", "libwallet_yescrypt.so")
wallet = ctypes.CDLL(LIB)
wallet.yescrypt_hash.argtypes = [ctypes.c_char_p, ctypes.c_char_p]


def pow_hash(header80: bytes) -> bytes:
    out = ctypes.create_string_buffer(32)
    wallet.yescrypt_hash(header80, out)
    return out.raw


def sha256d(b: bytes) -> bytes:
    return hashlib.sha256(hashlib.sha256(b).digest()).digest()


DIFF1 = 0x0000FFFF << 224  # yescrypt/scrypt-style pool difficulty 1


def target_for(diff: float) -> int:
    return int(DIFF1 / diff)


def nbits_target(nbits: int) -> int:
    exp, mant = nbits >> 24, nbits & 0x007FFFFF
    return mant << (8 * (exp - 3)) if exp > 3 else mant >> (8 * (3 - exp))


def nomp_prevhash_field(display_hex: str) -> str:
    """NOMP util.reverseByteOrder(): swap bytes in each word, reverse buffer."""
    b = bytearray(bytes.fromhex(display_hex))
    for i in range(8):
        b[4 * i:4 * i + 4] = b[4 * i:4 * i + 4][::-1]
    return bytes(b[::-1]).hex()


class Job:
    def __init__(self, jid, height, diff, clean, nbits):
        self.id = jid
        self.diff = diff
        self.clean = clean
        self.nbits = nbits
        self.prev_display = os.urandom(32).hex()
        hb = height.to_bytes(3, "little")
        # coinbase: version | 1 input | null prevout | script(len, push height, tag) | ... | extranonce goes here
        script_head = bytes([len(hb)]) + hb + b"/bsty-mock/"
        self.coinb1 = (struct.pack("<I", 1) + b"\x01" + b"\x00" * 32 + b"\xff\xff\xff\xff"
                       + bytes([len(script_head) + 8]) + script_head)
        self.coinb2 = (b"\xff\xff\xff\xff" + b"\x01" + struct.pack("<q", 367 * 10**8)
                       + b"\x19\x76\xa9\x14" + os.urandom(20) + b"\x88\xac" + b"\x00\x00\x00\x00")
        self.branches = [os.urandom(32) for _ in range(random.randint(0, 6))]
        self.version = 0x20000000
        self.ntime = int(time.time())
        self.seen = set()

    def notify(self):
        return [self.id, nomp_prevhash_field(self.prev_display), self.coinb1.hex(),
                self.coinb2.hex(), [b.hex() for b in self.branches],
                struct.pack(">I", self.version).hex(), struct.pack(">I", self.nbits).hex(),
                struct.pack(">I", self.ntime).hex(), self.clean]

    def header(self, xn1: bytes, xn2_hex: str, ntime_hex: str, nonce_hex: str) -> bytes:
        cb = self.coinb1 + xn1 + bytes.fromhex(xn2_hex) + self.coinb2
        root = sha256d(cb)
        for br in self.branches:
            root = sha256d(root + br)
        # NOMP serializeHeader: nonce|bits|ntime|reverse(root)|prevhash(display)|version, then reverse all
        h = (bytes.fromhex(nonce_hex) + struct.pack(">I", self.nbits) + bytes.fromhex(ntime_hex)
             + root[::-1] + bytes.fromhex(self.prev_display) + struct.pack(">I", self.version))
        assert len(h) == 80
        return h[::-1]


class Pool:
    def __init__(self, a):
        self.a = a
        self.jobs = {}
        self.job_counter = 0
        self.height = 1500000
        self.diff = a.diff
        self.stats = dict(connections=0, submitted=0, accepted=0, rejected=0, blocks=0,
                          reasons={}, pongs=0, get_version=0, max_share_diff=0.0)
        self.clients = set()
        self.total_accepted_before_reconnect = 0
        self.reconnected = False

    def new_job(self, clean):
        self.job_counter += 1
        if clean:
            self.height += 1
        # network target = 16x the share target, so some shares are "blocks"
        share_t = target_for(self.diff)
        net_t = min(share_t // 16, (1 << 255))
        size = (net_t.bit_length() + 7) // 8
        mant = net_t >> (8 * (size - 3)) if size > 3 else net_t << (8 * (3 - size))
        if mant & 0x00800000:
            mant >>= 8
            size += 1
        nbits = (size << 24) | mant
        j = Job("%x" % self.job_counter, self.height, self.diff, clean, nbits)
        self.jobs[j.id] = j
        if clean:
            for k in list(self.jobs):
                if k != j.id:
                    self.jobs[k].stale = True
        return j

    async def handle(self, reader, writer):
        self.stats["connections"] += 1
        xn1 = os.urandom(4)
        state = {"authorized": False, "xn1": xn1, "shares": 0}
        self.clients.add(writer)

        def send(obj):
            writer.write((json.dumps(obj) + "\n").encode())

        async def jobs_loop():
            n = 0
            while True:
                await asyncio.sleep(self.a.job_interval)
                n += 1
                if n % 3 == 0:
                    self.diff = self.a.diff * (2 if (n // 3) % 2 else 1)
                    send({"id": None, "method": "mining.set_difficulty", "params": [self.diff]})
                if n % 4 == 0:
                    send({"id": 9000 + n, "method": "mining.ping", "params": []})
                if n == 2:
                    send({"id": None, "method": "client.show_message", "params": ["hello from mock pool"]})
                    send({"id": 8000, "method": "client.get_version", "params": []})
                j = self.new_job(clean=(n % 2 == 0))
                send({"id": None, "method": "mining.notify", "params": j.notify()})
                await writer.drain()

        task = None
        try:
            while True:
                line = await reader.readline()
                if not line:
                    break
                msg = json.loads(line)
                m, mid, p = msg.get("method"), msg.get("id"), msg.get("params")
                if m is None:  # response to our ping / get_version
                    if msg.get("result") == "pong":
                        self.stats["pongs"] += 1
                    elif isinstance(msg.get("result"), str) and "bsty-miner" in msg["result"]:
                        self.stats["get_version"] += 1
                    continue
                if m == "mining.subscribe":
                    send({"id": mid, "result": [[["mining.notify", "ae68"]], xn1.hex(), 4], "error": None})
                elif m == "mining.authorize":
                    state["authorized"] = True
                    send({"id": mid, "result": True, "error": None})
                    send({"id": None, "method": "mining.set_difficulty", "params": [self.diff]})
                    j = self.new_job(clean=True)
                    send({"id": None, "method": "mining.notify", "params": j.notify()})
                    task = asyncio.ensure_future(jobs_loop())
                elif m == "mining.submit":
                    self.stats["submitted"] += 1
                    user, jid, xn2, ntime, nonce = p
                    err = None
                    j = self.jobs.get(jid)
                    if j is None:
                        err = [21, "Job not found", None]
                    elif getattr(j, "stale", False):
                        err = [21, "Stale share", None]
                    elif len(xn2) != 8 or len(nonce) != 8 or ntime != struct.pack(">I", j.ntime).hex():
                        err = [20, "Bad share parameters", None]
                    elif (xn2, nonce) in j.seen:
                        err = [22, "Duplicate share", None]
                    else:
                        j.seen.add((xn2, nonce))
                        hdr = j.header(state["xn1"], xn2, ntime, nonce)
                        hv = int.from_bytes(pow_hash(hdr), "little")
                        sd = DIFF1 / hv if hv else 1e30
                        self.stats["max_share_diff"] = max(self.stats["max_share_diff"], sd)
                        if hv > target_for(j.diff):
                            err = [23, "Low difficulty share (%.6g < %.6g)" % (sd, j.diff), None]
                        elif hv <= nbits_target(j.nbits):
                            self.stats["blocks"] += 1
                    if err:
                        self.stats["rejected"] += 1
                        self.stats["reasons"][err[1].split(" (")[0]] = self.stats["reasons"].get(err[1].split(" (")[0], 0) + 1
                        send({"id": mid, "result": None, "error": err})
                    else:
                        self.stats["accepted"] += 1
                        state["shares"] += 1
                        send({"id": mid, "result": True, "error": None})
                    if (self.a.reconnect_after and not self.reconnected
                            and state["shares"] >= self.a.reconnect_after):
                        self.reconnected = True
                        await writer.drain()
                        writer.close()
                        break
                await writer.drain()
        except (ConnectionError, json.JSONDecodeError):
            pass
        finally:
            if task:
                task.cancel()
            self.clients.discard(writer)

    async def run(self):
        ctx = None
        if self.a.tls_cert:
            import ssl
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(self.a.tls_cert, self.a.tls_key)
        srv = await asyncio.start_server(self.handle, "127.0.0.1", self.a.port, ssl=ctx)
        async with srv:
            await asyncio.sleep(self.a.duration)
        s = self.stats
        print(json.dumps(s, indent=1))
        if self.a.summary:
            with open(self.a.summary, "w") as f:
                json.dump(s, f)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=3333)
    ap.add_argument("--diff", type=float, default=0.05)
    ap.add_argument("--job-interval", type=float, default=8)
    ap.add_argument("--duration", type=float, default=90)
    ap.add_argument("--reconnect-after", type=int, default=0)
    ap.add_argument("--summary")
    ap.add_argument("--tls-cert")
    ap.add_argument("--tls-key")
    a = ap.parse_args()
    try:
        asyncio.run(Pool(a).run())
    except KeyboardInterrupt:
        sys.exit(0)
