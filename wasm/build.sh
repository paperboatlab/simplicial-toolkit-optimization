#!/usr/bin/env bash
# usage: wasm/build.sh [<out dir>] : build optimization.wasm (wasm/CMakeLists.txt) in paperboat's build image, pinned
# by digest (paperboat's runtimes/wasm-build/runtime.toml), offline, so the module is the same bytes on every machine
# and architecture. Writes <out dir>/optimization.wasm (default wasm/out) and prints its sha256. Needs podman or
# docker; OSQP's and QDLDL's tarballs are fetched here, outside the container, and checked against their sha256.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=${1:-$here/out}
image=ghcr.io/paperboatlab/paperboat-runtime-wasm-build@sha256:0532e3201248e4d1772c6d9c994e1b95af449e5ae3d7b74cc18d540a830fe6e6
# OSQP v1.0.0 and the QDLDL it clones (v0.1.8): name, URL, sha256
deps_list="osqp-v1.0.0.tar.gz https://github.com/osqp/osqp/archive/refs/tags/v1.0.0.tar.gz dd6a1c2e7e921485697d5e7cdeeb043c712526c395b3700601f51d472a7d8e48
qdldl-v0.1.8.tar.gz https://github.com/osqp/qdldl/archive/refs/tags/v0.1.8.tar.gz ecf113fd6ad8714f16289eb4d5f4d8b27842b6775b978c39def5913f983f6daa"
engine=${CONTAINER_ENGINE:-$(command -v podman || command -v docker)}
deps=${DEPS_DIR:-$HOME/.cache/optimization-wasm}
mkdir -p "$out" "$deps"
echo "$deps_list" | while read -r name url sha; do
  if [ ! -f "$deps/$name" ]; then
    curl -sSfL --retry 3 -o "$deps/$name.part" "$url"
    mv "$deps/$name.part" "$deps/$name"
  fi
  echo "$sha  $deps/$name" | sha256sum -c --quiet -
done
"$engine" run --rm --network=none -v "$root:/src:ro,z" -v "$deps:/deps:ro,z" -v "$out:/out:z" "$image" sh -euc '
  cmake -S /src/wasm -B /build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$WASI_SDK_PREFIX/share/cmake/wasi-sdk-p1.cmake" \
    -DWASI_SDK_PREFIX="$WASI_SDK_PREFIX" -DCMAKE_BUILD_TYPE=Release -DPAPERBOAT_SDK="$PAPERBOAT_SDK" \
    -DOSQP_TARBALL=/deps/osqp-v1.0.0.tar.gz -DQDLDL_TARBALL=/deps/qdldl-v0.1.8.tar.gz >&2
  cmake --build /build --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}" >&2
  cp /build/optimization.wasm /out/'
sha256sum "$out/optimization.wasm" | cut -d' ' -f1
