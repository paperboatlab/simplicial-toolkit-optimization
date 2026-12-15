#!/usr/bin/env bash
# usage: tests/ipopt-lookup.sh : ipopt.cmake finds Ipopt where Ubuntu puts its headers (include/coin) and where
# Homebrew's Ipopt 3.14 does (include/coin-or, #20), in a prefix of fake files, and nothing in an empty one.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd -P)
t=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$t"' EXIT
fail() { echo "ipopt-lookup.sh: $*" >&2; exit 1; }
lib=libipopt.so
[ "$(uname)" != Darwin ] || lib=libipopt.dylib
found() {  # <prefix>: the include folder and library ipopt.cmake finds there, one per line
  rm -rf "$t/build"
  # configure only: no build tool needed (true stands in for one)
  cmake -S "$here/ipopt-lookup" -B "$t/build" -DCMAKE_MAKE_PROGRAM="$(command -v true)" -DCMAKE_PREFIX_PATH="$1" -DCMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH=OFF \
    -DCMAKE_FIND_USE_CMAKE_SYSTEM_PATH=OFF > "$t/out" || fail "cmake failed: $(cat "$t/out")"
  sed -nE 's/^-- ipopt-(include|library)=//p' "$t/out"
}
for suffix in coin coin-or; do
  p=$t/$suffix
  mkdir -p "$p/include/$suffix" "$p/lib"
  touch "$p/include/$suffix/IpIpoptApplication.hpp" "$p/lib/$lib"
  [ "$(found "$p")" = "$(printf '%s\n%s' "$p/include/$suffix" "$p/lib/$lib")" ] ||
    fail "include/$suffix: found $(found "$p" | tr '\n' ' ')"
done
mkdir "$t/none"
[ "$(found "$t/none" | grep -vc NOTFOUND)" = 0 ] || fail "found Ipopt in an empty prefix"
echo "ipopt-lookup.sh: ok"
