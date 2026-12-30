#!/usr/bin/env bash
# From the repo root: bash scripts/test_native.sh [san]
set -euo pipefail
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=4
flags=(-std=c++17 -pthread -Inative -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers)
if [[ ${1:-} == san ]]; then
  flags+=(-O1 -g -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer)
  export UBSAN_OPTIONS=halt_on_error=1
else
  flags+=(-O3)
fi
out=$(mktemp -d)
printf 'Native tests and logs: %s\n' "$out"
compile() {
  local src=$1
  "${CXX:-g++}" "${flags[@]}" -c "$src" -o "$out/$(basename "$src" .cpp).o"
}
for src in native/engine/core/*.cpp; do compile "$src"; done
for test in native/tests/*_test.cpp; do
  name=$(basename "$test" .cpp)
  objects=("$out/cold_start.o")
  case "$name" in
    engine_audio_test|multi_cylinder_test) objects+=("$out/engine_audio.o");;
    bench_session_test|cutaway_test|teardown_test) objects=("$out"/*.o -lEGL -lGLESv2);;
  esac
  "${CXX:-g++}" "${flags[@]}" "$test" "${objects[@]}" -o "$out/$name"
  if ! "$out/$name" >"$out/$name.log" 2>&1; then
    tail -50 "$out/$name.log" >&2
    exit 1
  fi
  printf 'PASS %s\n' "$name"
done
