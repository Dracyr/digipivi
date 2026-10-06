# Commit messages

Follows [Chris Beams' seven rules](https://chris.beams.io/git-commit/) and
[joelparkerhenderson/git-commit-message](https://github.com/joelparkerhenderson/git-commit-message).
The short version, plus what this repo does differently.

## Subject

- One line, **50 characters or fewer**, capitalised, no trailing period.
- Imperative present active verb: Add, Drop, Fix, Port, Verify, Bind,
  Split, Release, Document.
- It must complete "If applied, this commit will ___".
- **No articles or filler.** `Bind SHIFT REG page section to engine`,
  not `Bind the SHIFT REG section of the page to the engine`.
- No prefixes or tags: no `digi-euclid:`, `pvbase:`, `feat:`. A split
  step or phase number belongs in the body.
- `and` in a subject usually means the commit does two things. Split it,
  or lead with the dominant change and cover the rest in the body.

## Body

- Blank line after the subject, wrapped at 72.
- **Why, not how**: the diff shows how. Say what was wrong, what it
  cost, and why this is the answer. Evidence (emulator runs, vector
  counts) earns a line when it is why the change can be trusted.
- Skip it for a change that needs no explanation.
- A few lines. Longer reasoning belongs in `docs/findings/` or
  `docs/plans/`, with the commit pointing there.
- Keep the `Co-Authored-By` / `Claude-Session` trailers.

## Shape of a series

- Atomic but layered: a reader follows the series as an argument, not a
  diary. Fold fixes into the commit that introduced the thing they fix
  (`jj squash --from FIX --into ORIG`); no "WIP", "checkpoint" or
  "fix review finding" commits in the history.
- Avoid commits over ~1000 changed lines, and 1-10 line commits that
  belong to a layer of a larger batch.

## Example

```
Turn DENS one pulse per detent

8/256 per detent was 2 pulses at 64 steps and half a pulse at 16.
```
