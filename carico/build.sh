#!/usr/bin/env bash
set -euo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$SRC")"
BIN="$ROOT/bin"
OBJ="$SRC/build_obj"
mkdir -p "$BIN" "$OBJ"

CC="${CC:-gcc}"
CXX="${CXX:-g++}"

echo "Compiling miniz..."
MINIZ_DEFS=(-DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_ARCHIVE_WRITING_APIS)
mzobjs=()
for mz in miniz.c miniz_zip.c miniz_tinfl.c; do
  mzobj="$OBJ/${mz%.c}.o"
  "$CC" -c -O2 -I"$SRC/vendor" "${MINIZ_DEFS[@]}" "$SRC/vendor/$mz" -o "$mzobj"
  mzobjs+=("$mzobj")
done

echo "Compiling main.cpp..."
"$CXX" -std=c++17 -O2 -I"$SRC" -c "$SRC/main.cpp" -o "$OBJ/main.o"

echo "Linking carico..."
if [[ "$(uname -s)" == "Linux" ]]; then
  "$CXX" "${mzobjs[@]}" "$OBJ/main.o" -o "$BIN/carico" -lcurl -static-libgcc -static-libstdc++
else
  "$CXX" "${mzobjs[@]}" "$OBJ/main.o" -o "$BIN/carico" -lcurl
fi

rm -rf "$OBJ"
echo "Build successful: $BIN/carico"