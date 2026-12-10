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
clone irpina/elekloader elekloader ec10b5853e4516351f2c459454742120d1f949bc
# digiemu: irpina/digiemu (0.4.1). It is cloned as ref/digiemumac,
# the name the tools use (it replaced the orwell68/digiemumac fork, which stops at 0.2).
clone irpina/digiemu digiemumac f57c2f237e84b8ff91bc3adb2a2931bccf9928e9
fetch() {  # zip-name syx-name sha256 [upload month]
  [[ -f firmware/$2 ]] || {
    curl -sSfL -A 'Mozilla/5.0' "https://www.elektron.se/wp-content/uploads/${4:-2026/10}/$1.zip" -o firmware/$1.zip
    unzip -o -q firmware/$1.zip -d firmware && rm firmware/$1.zip
  }
  echo "$3  firmware/$2" | sha256sum -c -
}
fetch Digitakt_OS1.54_dist Digitakt_OS1.54.syx f78ba80fa7b1da5fb0e1ff61ad61e9e71aafe79f4364fc49679f3651353e3cf6
fetch Digitone_and_Digitone_Keys_OS1.44_dist Digitone_and_Digitone_Keys_OS1.44.syx d4f200d04484333d82822db7744e6484d0def8f2db8ddf55ee2b780cc13c9659
# Digitone mk1 1.43: TARGET=dn143 (scripts/build-mod.sh). Elektron no longer serves it: optional.
fetch Digitone_and_Digitone_Keys_OS1.43_dist Digitone_and_Digitone_Keys_OS1.43.syx c5a54cc05b921f2e4bd814834c5365c2a5aa01d7772a9a2961fac1c3095bf9aa 2026/09 ||
  echo "warning: no Digitone OS 1.43 (TARGET=dn143 needs firmware/Digitone_and_Digitone_Keys_OS1.43.syx)" >&2
# The Digitone core and step fire our mods build on, from the elekloader commit they came from
# (a worktree of ref/elekloader per core version, ref/elekloader-core-<v>), into out/. Needs the
# ColdFire cross compiler (devenv).
mkdir -p out
FORK=https://github.com/Dracyr/elekloader   # our fork: core-dn1 5.4-pv1 (docs/findings/menukey.md)
core() {  # commit version sha256 [mod id version]: core-dn1, or another mod from that commit
  local wt=ref/elekloader-core-$2 dir=mods/${4:-core}-dn1 f=out/${4:-core}-${5:-$2}-os1.44.elemod
  [[ -f $f ]] || {
    [[ -d $wt ]] || { git -C ref/elekloader cat-file -e "$1^{commit}" 2>/dev/null ||
      git -C ref/elekloader fetch -q --depth 1 origin "$1" 2>/dev/null ||
      git -C ref/elekloader fetch -q --depth 1 "$FORK" "$1"
      git -C ref/elekloader worktree add -q "../elekloader-core-$2" "$1"; }
    (cd "$wt" && python3 -m elekloader.sdk.build $dir \
      --stock "$OLDPWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx")
    cp "$wt/$dir/out/${f#out/}" out/
  }
  echo "$3  $f" | sha256sum -c -
}
# core-dn1 5.4 and seq-events: what releases build on. 5.4-pv1: upstream 5.4 + core_menu_show and
# core_menu_shown, the fork's branch pv/core-menu-show (dulcarnon's FUNC+TRIG: docs/findings/menukey.md),
# for EMU_SET=fork only
core ec10b5853e4516351f2c459454742120d1f949bc 5.4 47293322d418ecdbbe2b41d9f74ee50cad100264fea52adf838058a79d70a1c6
core a6197b1c9c13bd6c2d741d9c6777590c12aede3b 5.4-pv1 79b6b941eaf1b48d1b26b0cd02cccb6a602a398240ff61abb86b0b40740dd4af
core ec10b5853e4516351f2c459454742120d1f949bc 5.4 bc94d500a81df894a99583d9271300d2e6eaf6103a817e7d9950d2aad7c53b68 seq-events 0.1
