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
    pkgs.python3
    pkgs.uv
    pkgs.git
    pkgs.curl
    pkgs.unzip
    pkgs.cmake # digiemu's patched Unicorn
  ];

  env.ELEKLOADER_CROSS = "m68k-unknown-linux-gnu-";

  enterShell = ''
    [ -d ref/elekloader ] && [ -f firmware/Digitone_and_Digitone_Keys_OS1.44.syx ] \
      || echo "run scripts/fetch-refs.sh first"
  '';
}
