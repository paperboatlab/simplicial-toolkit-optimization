> [!NOTE]
> Versions before 1.0.0 are pre-release software and may change.

# simplicial-toolkit-optimization

The optional optimization toolkit for [Paperboat](https://github.com/paperboatlab/paperboat): linear,
quadratic and nonlinear programs on the Flow page (`lp`, `qp`, `nlp`), solved by
[OSQP](https://osqp.org) and [NLopt](https://nlopt.readthedocs.io) (or, where it is installed,
[Ipopt](https://coin-or.github.io/Ipopt/)), in MATLAB fmincon's field names. Its `Workspace` is
also the per-step solver of the control toolkit's MPC.

**Docs:** <https://paperboatlab.org/toolkits/optimization/>, also in the Help window (F1) of
Paperboat. Their sources live with the code: `engine/toolkit/optimization/docs/` for the toolkit's
pages, and a block's notes in its folder (`src/optimization/<block>/doc.rst`); a block's ports and
params come from the catalog, so write only what the catalog can't say.

## Install

```sh
paperboat package install optimization   # from the index: the toolkit, JulixOptim.jl and the examples
```

## optimization.wasm

The toolkit's solves, the same code (`src/solver.cpp`, OSQP; `src/nlp.cpp`, NLopt), as a WebAssembly
module for [JulixOptim.jl](https://github.com/paperboatlab/JulixOptim.jl), so Julix and Simplicial give
the same answers (paperboatlab/paperboat#260). Its C ABI is `src/abi.cpp`: the problem's JSON in, the
result's JSON out.

```sh
wasm/build.sh            # in paperboat's pinned build image (podman or docker): wasm/out/optimization.wasm, its sha256
pip install --require-hashes -r wasm/requirements.txt
wasm/check.py wasm/out/optimization.wasm qp out.jsonl examples/opt-01-beam-sizing/beam.qp.json
```

The module is the same bytes on every machine: the build image is pinned by digest and the build is
offline. Each release tag attaches `optimization.wasm` and `optimization-wasm.tar.gz` (the same, for Julia's
`Artifacts.toml`), each with its sha256. Ipopt isn't in it: a nonlinear program that asks for
`"algorithm": "ipopt"` needs a C++ station.

## optimization.plugin.wasm

The whole toolkit (its blocks and steps) as Simplicial's WebAssembly host plugin (plugin ABI 1,
[simplicial#412](https://github.com/paperboatlab/simplicial/issues/412)), built by the same `wasm/build.sh` from the
same sources, flags, OSQP and NLopt (`wasm/plugin.cpp`, `paperboat_add_toolkit_plugin`). Paperboat's index pins it by
sha256, so `paperboat package install` installs the toolkit with no compiler, and the scratchpad and Python and Julia
stations run its blocks with the numbers a C++ station's module gives. Each release tag attaches
`optimization.plugin.wasm` and its sha256.

## CI

The build job checks out `paperboatlab/simplicial` and runs the engine's tests with this
toolkit overlaid; the validate job checks `toolkit.toml`; the plugin job installs it on an installed engine. The org
site (paperboatlab.github.io) builds the docs.
The wasm jobs build `optimization.wasm` on amd64 and arm64, check that the two are the same bytes and that
they give the native build's results on `examples/` and `wasm/problems/`, and attach it to a tag's release. They do
the same for `optimization.plugin.wasm`. The build job also runs every fixture problem through the toolkit's block
twice, compiled in and as the plugin on Wasmtime, and the two runs' records must be equal.

## Licence

GNU General Public License version 3 (see [LICENSE](LICENSE)). Installed by the user and never
bundled into a Paperboat release artifact.
