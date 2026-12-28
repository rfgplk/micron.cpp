#!/bin/sh
# Copyright (c) 2026- David Lucius Severus
# Distributed under the Boost Software License, Version 1.0
# See LICENSE or http://www.boost.org/LICENSE_1_0.txt

set -eu
cd "$(dirname "$0")/.."
mkdir -p references
fetch() {
  curl -fsSL --retry 2 --max-time 60 "$2" -o "references/$1.tmp"
  mv "references/$1.tmp" "references/$1"
}
fetch pe-format.md https://raw.githubusercontent.com/MicrosoftDocs/win32/docs/desktop-src/Debug/pe-format.md
fetch Mach-O_File_Format.pdf https://leopard-adc.pepas.com/documentation/DeveloperTools/Conceptual/MachORuntime/Mach-O_File_Format.pdf
apple=https://raw.githubusercontent.com/apple-oss-distributions
for name in loader fat nlist reloc; do
  fetch "macho-$name.h" "$apple/xnu/main/EXTERNAL_HEADERS/mach-o/$name.h"
done
fetch macho-variants.h "$apple/dyld/main/mach_o/FunctionVariants.h"
fetch macho-linkedit.hpp "$apple/ld64/main/src/ld/LinkEdit.hpp"
fetch macho-fixup-chains.h "$apple/dyld/main/include/mach-o/fixup-chains.h"
