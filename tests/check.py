"""Compare native C and C++ with Python and exhaustive segmentation."""
from itertools import repeat
from pathlib import Path
from random import Random
from struct import pack
import subprocess
import sys
from time import perf_counter

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "python"))
from unigram import Model

EXAMPLE = (ROOT / "example.ug1").read_bytes()


def wire(fallback, entries):
    return (f"UG1\t{fallback}\n" +
            "".join(f"{cost}\t{b.hex()}\n" for b, cost in entries)).encode("ascii")


def exhaustive(data, fallback, entries):
    # Enumerate every path. This deliberately uses no Viterbi recurrence.
    def paths(pos, cost, ids):
        if pos == len(data):
            yield cost, ids
            return
        yield from paths(pos + 1, cost + fallback, ids + [data[pos]])
        for token, (piece, value) in enumerate(entries, 256):
            if data.startswith(piece, pos):
                yield from paths(pos + len(piece), cost + value, ids + [token])
    return min(paths(0, 0, []))


def corpus():
    yield EXAMPLE, b"abcd", (2, [256, 258])  # greedy "abc" is too expensive
    yield EXAMPLE, b"", (0, [])
    yield EXAMPLE, b"\0\xffabcd", (202, [0, 255, 256, 258])
    yield wire(10, [(b"a", 5), (b"ab", 15)]), b"ab", (15, [256, 98])
    yield wire(1, [(b"a", 1), (b"aa", 2)]), b"aa", (2, [97, 97])
    yield wire(10, [(b"ab", 15), (b"a", 5)]), b"ab", (15, [256])
    yield wire(0, []), bytes(range(256)), (0, list(range(256)))
    yield wire(3, [(b"\0" * 32, 0)]), b"\0" * 32, (0, [256])
    yield wire(100, [("🌍".encode(), 2)]), "🌍".encode(), (2, [256])
    yield wire(10**9, []), b"x" * 262144, (262144 * 10**9, [120] * 262144)
    top = [(i.to_bytes(2, "little"), 1) for i in range(65536 - 256)]
    yield wire(4, top), top[-1][0], (1, [65535])

    rng = Random(394)
    for _ in range(300):
        pieces = {}
        for _ in range(rng.randrange(12)):
            pieces[bytes(rng.choices(b"abc", k=rng.randrange(1, 5)))] = rng.randrange(9)
        data = bytes(rng.choices(b"abc", k=rng.randrange(9)))
        fallback = rng.randrange(9)
        entries = list(pieces.items())
        yield wire(fallback, entries), data, exhaustive(data, fallback, entries)

    for bad in [b"", b"UG2\t1\n", b"UG1\t0", b"UG1\t00\n", b"UG1\t1\r\n",
                b"UG1\t-1\n", b"UG1\t1000000001\n", b"UG1\t99999999999\n",
                b"UG1\t1\n" + b"1\t00\n" * 65281, bytes(1048577)]:
        yield bad, b"x", None
    for bad in [b"\n", b"\t61\n", b"1\t\n", b"1\t6\n", b"1\tAF\n",
                b"1\tff\r\n", b"1\taz\n", b"-1\t62\n", b"0\t01\t02\n",
                b"2\t" + b"ff" * 33 + b"\n", b"4\t00\n0\t00\n",
                b"1\tfe\n3\tff", b"0\t\0\xff\n", b"0\n", b"1\t\xff0\n"]:
        yield b"UG1\t1\n" + bad, b"x", None
    yield EXAMPLE, b"x" * 262145, None


def check(binary):
    requests, expected = bytearray(), []
    invalid = 0
    for wire_data, data, gold in corpus():
        requests.extend(pack("<II", len(wire_data), len(data)) + wire_data + data)
        try:
            m = Model(wire_data)
            result = m.encode(data)
            assert (result.score, result.ids) == gold
            assert m.decode(iter(result.ids)) == data
            expected.append(" ".join(map(str, [result.score, *result.ids])))
        except ValueError:
            assert gold is None
            invalid += 1
            expected.append("ERR")
    actual = subprocess.check_output([binary], input=requests, timeout=60)
    assert actual == ("\n".join(expected) + "\n").encode("ascii")
    for bad in ([-1], [259], [True], [0.5], repeat(0, 262145)):
        try:
            Model(EXAMPLE).decode(bad)
        except (TypeError, ValueError):
            continue
        raise AssertionError("invalid ID sequence accepted")
    print(f"PASS: {len(expected)} cross-language cases including {invalid} rejected inputs")
    print("PASS: 300 seeded exhaustive oracles, ID 65535, cost bound, native error APIs")


def bench(binary):
    subprocess.run([binary, "--bench"], check=True, timeout=30)
    model = Model(EXAMPLE)
    data = b"abcd" * 65536
    start = perf_counter()
    result = model.encode(data)
    elapsed = perf_counter() - start
    assert result == ([256, 258] * 65536, 131072) and model.decode(result.ids) == data
    print(f"Python {elapsed:.6f} s")
    print("PASS: 262144 bytes, 131072 output IDs, score 131072 per implementation")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("tests require enabled assertions")
    exe = Path(sys.argv[1]).resolve() / "check"
    (bench if "--bench" in sys.argv else check)(exe)
