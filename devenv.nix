{ pkgs, ... }:

let
  m68k = pkgs.pkgsCross.m68k.buildPackages;
in
{
  # Unwrapped: nix's cc-wrapper needs an m68k glibc, which does not build on darwin.
  # Mods are freestanding, so a gcc without target libc is enough.
  packages = [
    m68k.binutils-unwrapped
    m68k.gccWithoutTargetLibc.cc
    (pkgs.python3.withPackages (ps: [ ps.pyghidra ])) # pyghidra: digiemu's tools/decompile.py, ghidraq.py
    pkgs.uv
    pkgs.git
    pkgs.curl
    pkgs.unzip
    pkgs.cmake # digiemu's patched Unicorn
    pkgs.ghidra # reading the firmware: ref/digiemumac/tools/ghidra.sh, decompile.py, ghidraq.py
  ];

  env.ELEKLOADER_CROSS = "m68k-unknown-linux-gnu-";
  # digiemu's Ghidra tools read these (they default to a Homebrew Ghidra)
  env.GHIDRA_INSTALL_DIR = "${pkgs.ghidra}/lib/ghidra";
  env.GHIDRA = "${pkgs.ghidra}/lib/ghidra/support/analyzeHeadless";
  env.JAVA_HOME = "${pkgs.openjdk21}"; # PyGhidra starts Ghidra's JVM itself (Ghidra 12: JDK 21)

  enterShell = ''
    # the project: no path element may start with a dot (Ghidra refuses it), so not under .devenv
    export GHIDRA_PROJ="$DEVENV_ROOT/out/ghidra"
    [ -d ref/elekloader ] && [ -f firmware/Digitone_and_Digitone_Keys_OS1.44.syx ] \
      || echo "run scripts/fetch-refs.sh first"
  '';
}
