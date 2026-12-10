/**
 * CI for the digipivi mods: host tests, the release image, the emulator suite, releases.
 *
 * The module only sets up the machine; the checks are the Makefile's. The only build
 * that leaves the engine is the mods' .elemod files (mods, publish); never a .syx.
 */
import { dag, Container, Directory, File, Platform, ReturnType, Secret, object, func, argument } from "@dagger.io/dagger"

// devenv.lock's nixpkgs: the Mac's m68k toolchain (gcc 16.2, binutils 2.46), cached for
// x86_64-linux and aarch64-linux.
const NIXPKGS = "github:NixOS/nixpkgs/73e728ddb6b7a12d18808f510813a13ee1fe4cce"
const NIX_IMAGE = "nixos/nix:2.35.2"
// Debian, not NixOS: uv's Python and the Unicorn wheel expect an FHS loader.
const DEBIAN_IMAGE = "debian:bookworm"
const UV_IMAGE = "ghcr.io/astral-sh/uv:0.12.17"
const CROSS = "m68k-unknown-linux-gnu-"
// Emulator checks at once: a session takes ~1.5 cores (the main CPU and the DSP's thread).
const EMU_JOBS = 6
const ALL_SETS = "pv,release,fork,punch,perform,remote,macro"

// Source filter for every `src` argument (docs/ and AGENTS.md: no check reads them, so a docs
// change reruns nothing). The TS introspector evaluates decorator arguments without
// module-level bindings, so the literal is repeated. Keep in sync:
// [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**",
//  "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"]

@object()
export class Digipivi {
  /**
   * Host tests (generators, parts, live engine, pitch) with the ColdFire size checks. On the
   * refs: src/base/pv.h includes elekloader's core3.h.
   */
  @func()
  async test(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    return await this.emulator(src, platform)
      .withExec(["make", "test"])
      .stdout()
  }

  /**
   * Every mod and both images (make prerelease: the release's and the prerelease's), with the
   * Unicorn crash check. Returns the build's summary and hashes.
   */
  @func()
  async release(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    return await this.emulator(src, platform)
      .withExec(["make", "prerelease"])
      .stdout()
  }

  /**
   * The emulator suite, as steps: each set's image built (scripts/emu-build.sh), booted once
   * (scripts/emu-boot.sh, cached by the image's bytes), then every check of the set
   * (scripts/emu-check.sh --list) its own step, `jobs` at a time, each with its own log. Returns
   * the report (tools/emu-report.py); fails with it if a check failed.
   * sets: comma-separated EMU_SETs (pv, release, fork, punch, perform, remote, macro).
   */
  @func()
  async emu(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    platform?: Platform,
    sets = "pv",
    jobs = EMU_JOBS,
  ): Promise<string> {
    const results = await Promise.all(sets.split(",").map(async (set) => {
      const booted = this.booted(src, set, platform)
      const names = (await booted.withExec(["scripts/emu-check.sh", "--list", set]).stdout()).split(/\s+/).filter((n) => n)
      return names.map((name) => ({ set, name, booted }))
    }))
    const checks = results.flat()
    const done = await pool(checks, jobs, async ({ set, name, booted }) => {
      const c = booted.withExec(["scripts/emu-check.sh", set, name], { expect: ReturnType.Any })
      await c.sync()
      return { set, name, json: c.file(`/src/out/emu-results/${name}.json`), log: c.file(`/src/out/emu-logs/${set}-${name}.log`) }
    })
    let dir = dag.directory()
    for (const d of done) {
      dir = dir.withFile(`emu-results/${d.set}-${d.name}.json`, d.json).withFile(`out/emu-logs/${d.set}-${d.name}.log`, d.log)
    }
    const report = this.base(platform)
      .withFile("/src/tools/emu-report.py", src.file("tools/emu-report.py"))
      .withDirectory("/src", dir)
      .withExec(["python3", "tools/emu-report.py", "--dir", "emu-results", "--groups"], { expect: ReturnType.Any })
    const text = await report.stdout()
    if ((await report.exitCode()) !== 0) throw new Error(text)
    return text
  }

  /**
   * A set's image, built from the source; the work folder of its boot mounted where the
   * checks read it. The boot sees only the image and its script, so it holds while the image
   * does.
   */
  booted(src: Directory, set: string, platform?: Platform): Container {
    const built = this.emulator(src, platform).withExec(["scripts/emu-build.sh", set])
    const syx = `out/dn144-emu-${set}.syx`
    const boot = this.prepared(src.file("scripts/fetch-refs.sh"), platform)
      .withFile("/src/scripts/emu-boot.sh", src.file("scripts/emu-boot.sh"))
      .withFile("/src/tests/smoke-dn1.keys", src.file("tests/smoke-dn1.keys"))
      .withFile(`/src/${syx}`, built.file(`/src/${syx}`))
      .withFile(`/src/${syx}.map.json`, built.file(`/src/${syx}.map.json`))
      .withEnvVariable("VERBOSE", "1")
      .withExec(["scripts/emu-boot.sh", syx, set])
      .directory(`/src/out/check-emu-${set}`)
    return built.withDirectory(`/src/out/check-emu-${set}`, boot)
  }

  /**
   * Everything CI runs: tests first (they fail fastest), then the release, then the
   * emulator suite on every set (each mod alone, and all together).
   */
  @func()
  async pr(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    platform?: Platform,
  ): Promise<string> {
    const out = [await this.test(src, platform), await this.release(src, platform)]
    out.push(await this.emu(src, platform, ALL_SETS))
    return out.join("\n")
  }

  /**
   * What a prerelease distributes (make prerelease's out/dist): the mods' .elemod files,
   * SHA256SUMS, NOTES.md and the resource report (no load: that is a published one's). Never a .syx.
   */
  @func()
  mods(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    platform?: Platform,
  ): Directory {
    return this.dist(src, "prerelease", platform).directory("/src/out/dist")
  }

  /**
   * Run every check, then publish out/dist as a release of `tag` on Forgejo, and on GitHub
   * given `github` (scripts/publish-release.sh): v<version> make release's, v<version>-pre<n>
   * make prerelease's. Returns the releases' URLs.
   */
  @func()
  async publish(
    @argument({ ignore: [".git/**", ".jj/**", "ref/**", "firmware/**", "out/**", ".devenv/**", ".direnv/**", "dagger/sdk/**", "**/node_modules/**", "**/__pycache__/**", "docs/**", "AGENTS.md"] }) src: Directory,
    tag: string,
    commit: string,
    token: Secret,
    github?: Secret,
    server = "https://git.pv.wtf",
    repo = "pv/digipivi",
    githubRepo = "Dracyr/digipivi",
  ): Promise<string> {
    await this.pr(src)
    let c = this.dist(src, tag.includes("-pre") ? "prerelease" : "release", undefined, true)
      .withSecretVariable("FORGEJO_TOKEN", token)
    if (github) c = c.withSecretVariable("GITHUB_TOKEN", github)
    return await c.withExec(["scripts/publish-release.sh", tag, commit, server, repo, githubRepo]).stdout()
  }

  /**
   * out/dist of `kind` (make release or make prerelease). load: with each mod's CPU share
   * (make load, ~25 min on the pv set's boot, the same exec as emu's so its cache holds), for
   * published ones.
   */
  dist(src: Directory, kind: string, platform?: Platform, load = false): Container {
    const c = load ? this.booted(src, "pv", platform).withExec(["make", "load"]) : this.emulator(src, platform)
    return c.withExec(["make", kind])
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
    return this.prepared(src.file("scripts/fetch-refs.sh"), platform)
      .withEnvVariable("VERBOSE", "1")  // logs as they run (build, boot, each check)
      .withDirectory("/src", src)
  }

  /**
   * The base with the pinned refs, the stock OS files and the Digitone core
   * (scripts/fetch-refs.sh) and digiemu with its patched Unicorn: no source, so it holds
   * until fetch-refs.sh changes.
   */
  prepared(fetchRefs: File, platform?: Platform): Container {
    return this.base(platform)
      .withFile("/src/scripts/fetch-refs.sh", fetchRefs)
      .withExec(["bash", "scripts/fetch-refs.sh"])
      .withWorkdir("/src/ref/digiemumac")
      .withExec(["uv", "sync", "--frozen"])
      .withExec(["bash", "tools/install-patched-unicorn.sh"])
      .withWorkdir("/src")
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

/** fn over items, at most n at once, in order. */
async function pool<T, R>(items: T[], n: number, fn: (item: T) => Promise<R>): Promise<R[]> {
  const out: R[] = new Array(items.length)
  let next = 0
  await Promise.all(Array.from({ length: Math.min(n, items.length) }, async () => {
    while (next < items.length) {
      const i = next++
      out[i] = await fn(items[i])
    }
  }))
  return out
}
