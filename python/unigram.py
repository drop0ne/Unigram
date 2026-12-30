"""UG1 minimum-cost segmentation over raw bytes. No model fitting or dependencies."""

from typing import Iterable, NamedTuple

MAX_INPUT = 262144


class Result(NamedTuple):
    ids: list[int]
    score: int


def _number(value):
    if (not 1 <= len(value) <= 10 or not value.isdigit()
            or (len(value) > 1 and value[0] == 48) or int(value) > 1_000_000_000):
        raise ValueError("invalid cost")
    return int(value)


class Model:
    """Construct from a UG1 vocabulary in bytes. Rows assign IDs in order."""

    def __init__(self, wire: bytes):
        if not isinstance(wire, bytes):
            raise TypeError("expected bytes")
        if len(wire) > 1048576 or not wire.startswith(b"UG1\t") or not wire.endswith(b"\n"):
            raise ValueError("invalid UG1 size or framing")
        if wire.count(b"\n") > 65536 - 256 + 1:
            raise ValueError("too many pieces")
        header, *rows = wire[:-1].split(b"\n")
        self._fallback = _number(header[4:])
        self._pieces = [bytes([i]) for i in range(256)]
        self._lookup = {}
        self._longest = [0] * 256
        for row in rows:
            value, _, raw = row.partition(b"\t")
            cost = _number(value)
            if (not 2 <= len(raw) <= 64 or len(raw) % 2
                    or any(c not in b"0123456789abcdef" for c in raw)):
                raise ValueError("invalid hex piece")
            piece = bytes.fromhex(raw.decode("ascii"))
            if piece in self._lookup:
                raise ValueError("duplicate piece")
            self._lookup[piece] = (len(self), cost)
            self._longest[piece[0]] = max(self._longest[piece[0]], len(piece))
            self._pieces.append(piece)

    def __len__(self):
        return len(self._pieces)

    def encode(self, data: bytes) -> Result:
        if not isinstance(data, bytes):
            raise TypeError("expected bytes")
        n = len(data)
        if n > MAX_INPUT:
            raise ValueError("input too large")
        cost = [0] * (n + 1)
        choice = [0] * n
        for pos in reversed(range(n)):
            byte = data[pos]
            best = (self._fallback + cost[pos + 1], byte)
            stop = min(n, pos + self._longest[byte])
            for end in range(pos + 1, stop + 1):
                hit = self._lookup.get(data[pos:end])
                if hit is not None:
                    token, price = hit
                    best = min(best, (price + cost[end], token))
            cost[pos], choice[pos] = best
        ids = []
        pos = 0
        while pos < n:
            token = choice[pos]
            ids.append(token)
            pos += len(self._pieces[token])
        return Result(ids, cost[0])

    def decode(self, ids: Iterable[int]) -> bytes:
        result = bytearray()
        for i, token in enumerate(ids):
            if type(token) is not int:
                raise TypeError("expected integer ID")
            if i >= MAX_INPUT or not 0 <= token < len(self):
                raise ValueError("too many IDs or unknown ID")
            result.extend(self._pieces[token])
        return bytes(result)
