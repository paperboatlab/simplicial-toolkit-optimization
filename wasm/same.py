"""Whether two runs gave the same answers: python3 wasm/same.py <native> <wasm>, two record files
(paperboat_optimization_flow_tests' OPTIMIZATION_RECORDS: "<case> <json or done>" per line) or two folders of
<kind>.jsonl (the C ABI's results, tests/abi_main.cpp and wasm/check.py).

QP and LP are the same bit for bit. An NLP (a .nlp.json case, or nlp.jsonl) solves through the expression
language, whose ^, exp, sin... are the C library's: glibc natively, wasi-libc in WebAssembly, and the two round a
few inputs differently. So an NLP's numbers match within 1e-9 relative (1e-9 absolute below 1), and everything
else, its status included, exactly. The module and optimization.wasm share wasi-libc, so they agree bit for bit.
"""

import json
import sys
from pathlib import Path

TOL = 1e-9


def close(a, b) -> bool:
    if isinstance(a, bool) or isinstance(b, bool) or isinstance(a, str) or a is None:
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b or abs(a - b) <= TOL * max(1.0, abs(a), abs(b))
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(close(x, y) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(close(a[k], b[k]) for k in a)
    return a == b


def same_line(a: str, b: str, nlp: bool) -> bool:
    if a == b:
        return True
    if not nlp:
        return False
    ha, _, ra = a.partition(" ")
    hb, _, rb = b.partition(" ")
    if ha != hb:
        return False
    try:
        return close(json.loads(ra), json.loads(rb))
    except json.JSONDecodeError:
        return False


def compare(name: str, native: list[str], wasm: list[str], nlp) -> int:
    if len(native) != len(wasm):
        print(f"{name}: {len(native)} lines natively, {len(wasm)} in WebAssembly")
        return 1
    bad = 0
    for a, b in zip(native, wasm):
        if not same_line(a, b, nlp(a)):
            print(f"{name}:\n  native {a}\n  wasm   {b}")
            bad += 1
    return bad


def main() -> int:
    native, wasm = Path(sys.argv[1]), Path(sys.argv[2])
    bad = 0
    if native.is_dir():
        for f in sorted(native.glob("*.jsonl")):
            lines = lambda p: [f"- {line}" for line in p.read_text().splitlines()]
            bad += compare(f.name, lines(f), lines(wasm / f.name), lambda _, n=f.name == "nlp.jsonl": n)
        if sorted(p.name for p in native.glob("*.jsonl")) != sorted(p.name for p in wasm.glob("*.jsonl")):
            print("the two folders hold different kinds")
            bad += 1
    else:
        bad += compare(
            native.name,
            sorted(native.read_text().splitlines()),
            sorted(wasm.read_text().splitlines()),
            lambda line: line.split(" ", 1)[0].endswith(".nlp.json"),
        )
    print("the same answers" if not bad else f"answers that differ: {bad}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
