#!/bin/bash
# Fetch and prepare the local toolchain under toolchain/ (everything it downloads or builds is git-ignored):
#   ps5-payload-sdk/   ps5-payload-dev SDK v0.50 with a newer crt1.o - the loader payload (native/one/build.sh)
#   sdk285/            ps5-payload-dev SDK v0.42 + link stubs for libSceAgc / libSceAgcDriver - the module
#   bin/ps5-native-tool  the module's SCE link step (native/tool)
# Needs: curl, unzip, tar, make, clang/clang++ (the x86_64-sie-ps5 target), ld.lld. Safe to run again.
set -euo pipefail
TC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ "$(uname -s)" = "Darwin" ] && command -v brew >/dev/null 2>&1; then
  LLVM_P="$(brew --prefix llvm 2>/dev/null || true)"
  LLD_P="$(brew --prefix lld 2>/dev/null || true)"
  [ -d "$LLVM_P/bin" ] && export PATH="$LLVM_P/bin:$PATH"
  [ -d "$LLD_P/bin" ] && export PATH="$LLD_P/bin:$PATH"
fi
CLANG_BIN="${PS5_CLANG:-$(command -v clang)}"
CLANGXX_BIN="${CXX:-$(command -v clang++)}"
LLD_BIN="${LLD:-$(command -v ld.lld)}"
REL=https://github.com/ps5-payload-dev/sdk/releases/download
fetch() { # <version> <dir>
  [ -d "$TC/$2" ] && return 0
  mkdir -p "$TC/dl" "$TC/tmp-$2"
  curl -fsSL -o "$TC/dl/sdk-$1.zip" "$REL/$1/ps5-payload-sdk.zip"
  unzip -q "$TC/dl/sdk-$1.zip" -d "$TC/tmp-$2"
  mv "$TC/tmp-$2/ps5-payload-sdk" "$TC/$2"
  rmdir "$TC/tmp-$2"
}
fetch v0.50 ps5-payload-sdk
fetch v0.42 sdk285
# v0.50's startup code does not know firmware 14.23, 14.40 and 14.42: a payload stops there before its first line. Its
# source at this commit does (crt/kernel.c, kernel_procio.c, rtld.c); nothing else of the SDK is newer.
SDK_CRT=dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0
sdk_crt() {
  [ -f "$TC/ps5-payload-sdk/crt-$SDK_CRT" ] && return 0
  local T="$TC/tmp-crt"
  rm -rf "$T"; mkdir -p "$TC/dl" "$T"
  curl -fsSL -o "$TC/dl/sdk-crt.tar.gz" "${SDK_CRT_URL:-https://github.com/ps5-payload-dev/sdk/archive/$SDK_CRT.tar.gz}"
  tar -xzf "$TC/dl/sdk-crt.tar.gz" -C "$T" --strip-components=1
  make -s -C "$T/crt" LLVM_CONFIG=true CC="$CLANG_BIN" LD="$LLD_BIN" crt1.o
  cp "$T/crt/crt1.o" "$TC/ps5-payload-sdk/target/lib/crt1.o"
  touch "$TC/ps5-payload-sdk/crt-$SDK_CRT"
  rm -rf "$T"
}
sdk_crt
# link stubs: the SDK has none for the two AGC libraries. They carry only the export names and the SONAME the SCE
# link step reads (toolchain/stubs/*.txt: what the driver archives and the module import); never deployed.
mkdir -p "$TC/dl"
for lib in libSceAgc libSceAgcDriver; do
  src="$TC/dl/stub-$lib.c"
  obj="$TC/dl/stub-$lib.o"
  sed 's/.*/__attribute__((visibility("default"))) void &(void){}/' "$TC/stubs/$lib.txt" > "$src"
  # -fno-visibility-from-dllstorageclass: the PS5 target otherwise hides every symbol not marked dllexport (clang 18:
  # stubs with no exports, every AGC call undefined at the module link)
  "$CLANG_BIN" --target=x86_64-sie-ps5 -fPIC -fvisibility=default -fno-visibility-from-dllstorageclass -c -o "$obj" "$src"
  "$LLD_BIN" -m elf_x86_64 --shared -soname="$lib.sprx" --hash-style=both -o "$TC/sdk285/target/lib/$lib.so" "$obj"
  rm -f "$src" "$obj"
done
mkdir -p "$TC/bin"
"$CLANGXX_BIN" -O2 -std=c++20 "$TC"/../native/tool/*.cpp -lz -o "$TC/bin/ps5-native-tool"
echo "toolchain ready: $TC (source toolchain/env.sh, or run toolchain/build-all.sh)"
