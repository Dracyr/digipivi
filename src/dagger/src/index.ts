/**
 * CI for the digipivi mods: host tests, the release image, the emulator suite, releases.
 *
 * The module only sets up the machine; the checks are the Makefile's. The only build
 * that leaves the engine is the mods' .elemod files (mods, publish); never a .syx.
 */
import { dag, Container, Directory, Platform, Secret, object, func, argument } from "@dagger.io/dagger"

// devenv.lock's nixpkgs: the Mac's m68k toolchain (gcc 16.2, binutils 2.46), cached for
// x86_64-linux and aarch64-linux.
const NIXPKGS = "github:NixOS/nixpkgs/73e728ddb6b7a12d18808f510813a13ee1fe4cce"
const NIX_IMAGE = "nixos/nix:2.35.2"
// Debian, not NixOS: uv's Python and the Unicorn wheel expect an FHS loader.
const DEBIAN_IMAGE = "debian:bookworm"
const UV_IMAGE = "ghcr.io/astral-sh/uv:0.12.17"
const CROSS = "m68k-unknown-linux-gnu-"
// make emu with sessions for two thirds of the cores (~1.5 cores each)
const EMU = ["bash", "-c", "EMU_JOBS=$(( $(nproc) * 2 / 3 > 0 ? $(nproc) * 2 / 3 : 1 )) make emu"]

// Source filter for every `src` argument. The TS introspector evaluates decorator
// arguments without module-level bindings, so the literal is repeated. Keep in sync:
// [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**",
//  "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"]

@object()
export class Digipivi {
  /**
   * Host tests (generators, parts, live engine, pitch) with the ColdFire size checks.
   */
  @func()
  async test(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    return await this.base(platform)
      .withDirectory("/src", src)
      .withExec(["make", "test"])
      .stdout()
  }

  /**
   * The release image (core + pvbase + pvturing + pveuclid), with the Unicorn crash
   * check. Returns the build's summary and hashes.
   */
  @func()
  async release(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    return await this.emulator(src, platform)
      .withExec(["make", "release"])
      .stdout()
  }

  /**
   * The emulator suite on the release image: goldens and model checks. Sessions take
   * ~1.5 cores each, so it runs two thirds of the cores' worth.
   */
  @func()
  async emu(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    return await this.emulator(src, platform)
      .withExec(EMU)
      .stdout()
  }

  /**
   * Everything CI runs: tests first (they fail fastest), then the release, then the
   * emulator suite.
   */
  @func()
  async pr(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    const out = [await this.test(src, platform), await this.release(src, platform)]
    out.push(await this.emu(src, platform))
    return out.join("\n")
  }

  /**
   * What a release distributes (scripts/dist.sh): the three mods' .elemod files,
   * SHA256SUMS, NOTES.md and the resource report (no load: that is the release's). Never a .syx.
   */
  @func()
  mods(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    platform?: Platform,
  ): Directory {
    return this.dist(src, platform).directory("/src/out/dist")
  }

  /**
   * Run every check, then publish the mods as a Forgejo release of `tag` (v<version>).
   * Returns the release's URL.
   */
  @func()
  async publish(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "src/dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**"] }) src: Directory,
    tag: string,
    token: Secret,
    server = "https://git.pv.wtf",
    repo = "pv/digipivi",
  ): Promise<string> {
    await this.pr(src)
    return await this.dist(src, undefined, true)
      .withSecretVariable("FORGEJO_TOKEN", token)
      .withExec(["scripts/publish-release.sh", tag, server, repo])
      .stdout()
  }

  /**
   * out/dist (scripts/dist.sh). load: with each mod's CPU share (make load, ~12 min on
   * make emu's boot, the same exec as emu's so its cache holds), for releases.
   */
  dist(src: Directory, platform?: Platform, load = false): Container {
    const built = this.emulator(src, platform)
    return (load ? built.withExec(EMU).withExec(["make", "load"]) : built.withExec(["make", "release"]))
      .withExec(["scripts/dist.sh"])
  }

  /**
   * Debian with the host tools (gcc for the host tests, cmake and pkg-config for Unicorn, perl's shasum)
   * and the m68k toolchain on PATH.
   */
  @func()
  base(platform?: Platform): Container {
    const tools = this.toolchain(platform)
    return dag
      .container({ platform })
      .from(DEBIAN_IMAGE)
      // One exec: a cached index with a fresh install fetches pool files Debian dropped.
      .withExec(["sh", "-c",
        "apt-get update && apt-get install -y --no-install-recommends build-essential cmake pkg-config git curl ca-certificates unzip python3 perl && rm -rf /var/lib/apt/lists/*"])
      .withFile("/usr/local/bin/uv", dag.container({ platform }).from(UV_IMAGE).file("/uv"))
      .withDirectory("/nix/store", tools.directory("/store"))
      .withDirectory("/opt/m68k/bin", tools.directory("/m68k-bin"))
      .withEnvVariable("PATH", "/opt/m68k/bin:${PATH}", { expand: true })
      .withEnvVariable("ELEKLOADER_CROSS", CROSS)
      .withWorkdir("/src")
  }

  /**
   * The base with the pinned refs, the stock OS files and the Digitone core
   * (scripts/fetch-refs.sh), digiemu with its patched Unicorn, then the source. The
   * layers before the source hold until fetch-refs.sh (its pins) changes.
   */
  emulator(src: Directory, platform?: Platform): Container {
    return this.base(platform)
      .withFile("/src/scripts/fetch-refs.sh", src.file("scripts/fetch-refs.sh"))
      .withExec(["bash", "scripts/fetch-refs.sh"])
      .withWorkdir("/src/ref/digiemumac")
      .withExec(["uv", "sync", "--frozen"])
      .withExec(["bash", "tools/install-patched-unicorn.sh"])
      .withWorkdir("/src")
      .withEnvVariable("VERBOSE", "1")  // logs as they run (build, boot, each check)
      .withDirectory("/src", src)
  }

  /**
   * The m68k toolchain from the pinned nixpkgs: its store closure in /store and links to
   * its programs in /m68k-bin. Store paths run anywhere once the closure sits at /nix/store.
   */
  toolchain(platform?: Platform): Container {
    const pkgs = `${NIXPKGS}#legacyPackages.$(uname -m)-linux.pkgsCross.m68k.buildPackages`
    return dag
      .container({ platform })
      .from(NIX_IMAGE)
      .withExec(["sh", "-c", [
        "set -e",
        `paths=$(nix --extra-experimental-features 'nix-command flakes' build --no-link --print-out-paths ${pkgs}.binutils-unwrapped ${pkgs}.gccWithoutTargetLibc.cc)`,
        "mkdir -p /store /m68k-bin",
        "for p in $(nix-store -qR $paths); do cp -a $p /store/; done",
        "for p in $paths; do [ ! -d $p/bin ] || ln -s $p/bin/* /m68k-bin/; done",
      ].join("\n")])
  }
}
