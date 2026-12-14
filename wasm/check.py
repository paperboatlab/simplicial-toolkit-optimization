#!/usr/bin/env python3
"""usage: wasm/check.py <optimization.wasm> <lp|qp|nlp> <out.jsonl> <problem.json>... : solve each problem in the
module, in Wasmtime with the station engine's config (paperboat's module_cache_wasmtime.cpp), and write each result
JSON without its solve_time to <out.jsonl>, one per line, as the toolkit's paperboat_optimization_abi
(tests/abi_main.cpp) writes the native build's. What the solver prints goes to stdout. Needs `pip install
--require-hashes -r wasm/requirements.txt` (wasmtime 48.0.0)."""

import json
import sys

import wasmtime


def engine() -> wasmtime.Engine:
    c = wasmtime.Config()
    c.wasm_relaxed_simd = False
    c.wasm_relaxed_simd_deterministic = True
    c.wasm_threads = False
    c.wasm_simd = True
    c.cranelift_nan_canonicalization = False
    c.wasm_exceptions = True
    return wasmtime.Engine(c)


class Module:
    def __init__(self, path: str):
        e = engine()
        self.store = wasmtime.Store(e)
        wasi = wasmtime.WasiConfig()
        wasi.inherit_stdout()
        wasi.inherit_stderr()
        self.store.set_wasi(wasi)
        linker = wasmtime.Linker(e)
        linker.define_wasi()
        inst = linker.instantiate(self.store, wasmtime.Module.from_file(e, path))
        self.x = inst.exports(self.store)
        self.x["_initialize"](self.store)  # a reactor: its constructors
        assert self.x["pb_opt_abi"](self.store) == 2

    def solve(self, kind: str, text: bytes) -> dict:
        s, x = self.store, self.x
        mem = x["memory"]
        ptr = x["pb_opt_alloc"](s, len(text))
        mem.write(s, text, ptr)
        out = x["pb_opt_solve"](s, {"lp": 0, "qp": 1, "nlp": 2}[kind], ptr, len(text))
        size = x["pb_opt_result_size"](s)
        result = json.loads(bytes(mem.read(s, out, out + size)))
        x["pb_opt_free"](s, ptr)
        return result


def main() -> int:
    if len(sys.argv) < 5:
        print(__doc__, file=sys.stderr)
        return 2
    m = Module(sys.argv[1])
    code = 0
    with open(sys.argv[3], "w") as out:
        for f in sys.argv[4:]:
            with open(f, "rb") as problem:
                r = m.solve(sys.argv[2], problem.read())
            r.pop("solve_time", None)
            out.write(json.dumps(r, separators=(",", ":")) + "\n")
            code |= "error" in r
    return code


if __name__ == "__main__":
    sys.exit(main())
