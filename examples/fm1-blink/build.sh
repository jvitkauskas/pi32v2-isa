#!/bin/sh
# SPDX-FileCopyrightText: 2026 Julius Vitkauskas
# SPDX-License-Identifier: MIT-0
# Build the blink application, and the C++ one (morse.cpp), with the open toolchain only: clang (C, C++ and the
# start-up), ld.lld, and this repo's fm1app.py for the .fwsc packages.
#   examples/fm1-blink/build.sh LLVM_BIN_DIR OUTDIR [-DAUTOTEST]
set -eu
bin=$1 out=$2; shift 2
here=$(dirname "$0")
mkdir -p "$out"
"$bin/clang" --target=pi32v2 -O2 -c "$here/crt0.S" -o "$out/crt0.o"
"$bin/clang" --target=pi32v2 -O2 -ffreestanding "$@" -c "$here/blink.c" -o "$out/blink.o"
"$bin/ld.lld" -T "$here/fm1.ld" "$out/crt0.o" "$out/blink.o" -o "$out/blink.elf"
python3 "$here/../../tools/hwtest/fm1app.py" "$out/blink.fwsc" --from-elf "$out/blink.elf"

# C++ with the package's libc++ and picolibc, which clang++ finds and links by itself
"$bin/clang++" --target=pi32v2 -mcpu=ac791n -Os -std=c++23 -fno-exceptions -fno-c++-static-destructors \
  -ffunction-sections -fdata-sections "$@" -c "$here/morse.cpp" -o "$out/morse.o"
"$bin/clang++" --target=pi32v2 -mcpu=ac791n -nostartfiles -Wl,--gc-sections -T "$here/fm1.ld" "$out/crt0.o" \
  "$out/morse.o" -o "$out/morse.elf"
python3 "$here/../../tools/hwtest/fm1app.py" "$out/morse.fwsc" --from-elf "$out/morse.elf"
