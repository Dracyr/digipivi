#!/usr/bin/env bash
# Clone the reference repos into ref/, fetch the stock OS files into firmware/ and build the
# Digitone cores into out/.
# All gitignored. Each OS file is checked against elekloader's hash.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p ref firmware
clone() {  # github-repo dir commit: that commit alone; an existing clone elsewhere only warns
  local d=ref/$2
  [[ -d $d ]] || {
    git init -q "$d" && git -C "$d" remote add origin "https://github.com/$1"
    git -C "$d" fetch -q --depth 1 origin "$3" && git -C "$d" checkout -q FETCH_HEAD
  }
  [[ $(git -C "$d" rev-parse HEAD) == "$3" ]] || echo "warning: $d is not at $3" >&2
}
clone irpina/elekloader elekloader 6f378ce437f42481b80a5404f43bb135a2459b6c
clone irpina/digihealth digihealth 6d2a95605901f4f5ea6301dbad16e573380331a6
clone Bezronczek/digikit digikit 76fe843def57ab6d6de8ff85df30ddb3ee88c38e
# digiemu: irpina/digiemu (0.3.0+: Digitone OS 1.44, MIDI). It is cloned as ref/digiemumac,
# the name the tools use (it replaced the orwell68/digiemumac fork, which stops at 0.2).
clone irpina/digiemu digiemumac c1b5735835923e328f8b4950d6ba927875e5b669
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
# The Digitone cores our mods build on, from the elekloader commit each came from (a worktree
# of ref/elekloader per version, ref/elekloader-core-<v>), into out/. Needs the ColdFire cross
# compiler (devenv). 2.2 = 6f378ce (not in a release).
mkdir -p out
core() {  # commit version sha256
  local wt=ref/elekloader-core-$2 f=out/core-$2-os1.44.elemod
  [[ -f $f ]] || {
    [[ -d $wt ]] || { git -C ref/elekloader cat-file -e "$1^{commit}" 2>/dev/null ||
      git -C ref/elekloader fetch -q --depth 1 origin "$1"
      git -C ref/elekloader worktree add -q "../elekloader-core-$2" "$1"; }
    (cd "$wt" && python3 -m elekloader.sdk.build mods/core-dn1 \
      --stock "$OLDPWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx")
    cp "$wt/mods/core-dn1/out/core-$2-os1.44.elemod" out/
  }
  echo "$3  $f" | sha256sum -c -
}
core 6f378ce437f42481b80a5404f43bb135a2459b6c 2.2 d153dcd283224249661a9eb5b2255cef7dc30f89c8f7b0e0f56f358e36fde213
