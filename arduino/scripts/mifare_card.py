#!/usr/bin/env python3
"""Simulated Mifare Classic 1K card.

Connecting to the simulated reader == putting the card on it.
Disconnecting (Ctrl-C) == removing the card.

Usage:
    ./mifare_card.py [--host 127.0.0.1] [--port 5555] [--uid 01020304]
                     [--image card.bin] [--type 1k|other]

With --image the 1 KiB card content is loaded from / saved to that file.
"""
import argparse
import os
import socket
import sys

CMD_DETECT, CMD_AUTH_A, CMD_READ, CMD_WRITE, CMD_STOP = 1, 2, 3, 4, 5

# MFRC522 status codes (same as the firmware sees)
ST_OK, ST_ERROR, ST_TIMEOUT, ST_INVALID, ST_NACK = 0, 1, 3, 6, 0xFF

NUM_BLOCKS = 64
DEFAULT_TRAILER = bytes.fromhex("FFFFFFFFFFFF" "FF078069" "FFFFFFFFFFFF")

CMD_NAMES = {1: "DETECT", 2: "AUTH_A", 3: "READ", 4: "WRITE", 5: "STOP"}


class Card:
    def __init__(self, uid: bytes, image: str | None, card_type: str):
        self.uid = uid
        self.image = image
        self.card_type = card_type
        self.auth_sector = None
        self.blocks = self._load()

    def _fresh(self):
        blocks = [bytes(16) for _ in range(NUM_BLOCKS)]
        bcc = 0
        for b in self.uid:
            bcc ^= b
        blocks[0] = (self.uid + bytes([bcc, 0x08, 0x04, 0x00]) + bytes(8))[:16]
        for s in range(NUM_BLOCKS // 4):
            blocks[s * 4 + 3] = DEFAULT_TRAILER
        return blocks

    def _load(self):
        if self.image and os.path.exists(self.image):
            data = open(self.image, "rb").read()
            if len(data) == NUM_BLOCKS * 16:
                return [data[i * 16:(i + 1) * 16] for i in range(NUM_BLOCKS)]
            print(f"warning: {self.image} has wrong size, starting with blank card")
        return self._fresh()

    def _save(self):
        if self.image:
            with open(self.image, "wb") as f:
                f.write(b"".join(self.blocks))

    # --- command handlers: each returns (status, payload) ---------------------
    def detect(self, _p):
        self.auth_sector = None
        if self.card_type != "1k":
            return 2, b""  # wrong card type
        return 0, self.uid

    def auth_a(self, p):
        if len(p) != 7 or p[0] >= NUM_BLOCKS:
            return ST_INVALID, b""
        sector = p[0] // 4
        key = p[1:7]
        if key == self.blocks[sector * 4 + 3][:6]:
            self.auth_sector = sector
            return ST_OK, b""
        # On real hardware a failed auth leaves the card silent.
        self.auth_sector = None
        return ST_TIMEOUT, b""

    def read(self, p):
        if len(p) != 1 or p[0] >= NUM_BLOCKS:
            return ST_INVALID, b""
        block = p[0]
        if self.auth_sector != block // 4:
            return ST_NACK, b""
        data = self.blocks[block]
        if block % 4 == 3:  # sector trailer: Key A is never readable
            data = bytes(6) + data[6:]
        return ST_OK, data

    def write(self, p):
        if len(p) != 17 or p[0] >= NUM_BLOCKS:
            return ST_INVALID, b""
        block = p[0]
        if self.auth_sector != block // 4:
            return ST_NACK, b""
        self.blocks[block] = bytes(p[1:])
        self._save()
        return ST_OK, b""

    def stop(self, _p):
        self.auth_sector = None
        return ST_OK, b""


def recv_exact(sock, n):
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("reader closed the connection")
        buf += chunk
    return buf


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=5555)
    ap.add_argument("--uid", default="01020304", help="hex UID (4 or 7 bytes)")
    ap.add_argument("--image", help="file to load/save the card contents")
    ap.add_argument("--type", default="1k", choices=["1k", "other"],
                    help="'other' makes the reader report a wrong card type")
    args = ap.parse_args()

    card = Card(bytes.fromhex(args.uid), args.image, args.type)
    handlers = {
        CMD_DETECT: card.detect,
        CMD_AUTH_A: card.auth_a,
        CMD_READ: card.read,
        CMD_WRITE: card.write,
        CMD_STOP: card.stop,
    }

    sock = socket.create_connection((args.host, args.port))
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    print(f"Card {card.uid.hex().upper()} placed on reader {args.host}:{args.port}. Ctrl-C to remove.")

    try:
        while True:
            cmd, plen = recv_exact(sock, 2)
            payload = recv_exact(sock, plen) if plen else b""
            handler = handlers.get(cmd)
            status, data = handler(payload) if handler else (ST_ERROR, b"")
            print(f"{CMD_NAMES.get(cmd, cmd):7} {payload.hex():40} -> status={status} {data.hex()}")
            sock.sendall(bytes([status, len(data)]) + data)
    except ConnectionError as e:
        print(e)
    except KeyboardInterrupt:
        print("\nCard removed.")
    finally:
        sock.close()


if __name__ == "__main__":
    sys.exit(main())
