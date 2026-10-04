#!/usr/bin/env bash
# Clone the reference repos into ref/ and fetch the stock OS files into firmware/.
# Both directories are gitignored. Each OS file is checked against elekloader's hash.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p ref firmware
for r in irpina/elekloader orwell68/digiemumac irpina/digihealth Bezronczek/digikit; do
  [[ -d ref/${r#*/} ]] || git clone -q --depth 1 "https://github.com/$r" "ref/${r#*/}"
done
fetch() {  # zip-name syx-name sha256 [upload month]
  [[ -f firmware/$2 ]] || {
    curl -sSfL -A 'Mozilla/5.0' "https://www.elektron.se/wp-content/uploads/${4:-2026/10}/$1.zip" -o firmware/$1.zip
    unzip -o -q firmware/$1.zip -d firmware && rm firmware/$1.zip
  }
  echo "$3  firmware/$2" | sha256sum -c -
}
fetch Digitakt_OS1.54_dist Digitakt_OS1.54.syx f78ba80fa7b1da5fb0e1ff61ad61e9e71aafe79f4364fc49679f3651353e3cf6
fetch Digitone_and_Digitone_Keys_OS1.44_dist Digitone_and_Digitone_Keys_OS1.44.syx d4f200d04484333d82822db7744e6484d0def8f2db8ddf55ee2b780cc13c9659
# Digitone mk1 1.43: only to find 1.44 addresses by their 1.43 bytes (digihealth's dn143.inc).
fetch Digitone_and_Digitone_Keys_OS1.43_dist Digitone_and_Digitone_Keys_OS1.43.syx c5a54cc05b921f2e4bd814834c5365c2a5aa01d7772a9a2961fac1c3095bf9aa 2026/09
