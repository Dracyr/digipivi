#!/usr/bin/env bash
# Publish out/dist (make release, or make prerelease) as a release of TAG on Forgejo, and on
# GitHub when GITHUB_TOKEN is set (the mirror the elekloader shop reads; it skips prereleases).
# TAG: v<version> for a release, v<version>-pre<n> for a prerelease (mods/dulcarnon/mod.json).
# Usage: FORGEJO_TOKEN=... [GITHUB_TOKEN=...] scripts/publish-release.sh TAG COMMIT SERVER REPO [GITHUB_REPO]
#   e.g. scripts/publish-release.sh v0.13 "$(git rev-parse HEAD)" https://git.pv.wtf pv/digipivi Dracyr/digipivi
set -euo pipefail
cd "$(dirname "$0")/.."
tag=$1 commit=$2 server=$3 repo=$4 ghrepo=${5:-Dracyr/digipivi}
ver=$(python3 -c 'import json; print(json.load(open("mods/dulcarnon/mod.json"))["version"])')
case $tag in
  v$ver)         pre=false; [[ ! -f out/dist/pvpunch-$ver.elemod ]] || { echo "$tag: out/dist is a prerelease's (make release)" >&2; exit 2; } ;;
  v$ver-pre[0-9]*) pre=true; [[ -f out/dist/pvpunch-$ver.elemod ]] || { echo "$tag: out/dist is a release's (make prerelease)" >&2; exit 2; } ;;
  *) echo "tag $tag is not v$ver or v$ver-pre<n> (mods/dulcarnon/mod.json)" >&2; exit 2 ;;
esac
files=()
for f in out/dist/*; do
  case $f in *.elemod|*/thumb-*.png|*/SHA256SUMS|*/RESOURCES.md|*/resources.json) files+=("$f") ;;
    */NOTES.md) ;; *) echo "refusing to publish $f" >&2; exit 2 ;; esac
done
body=$(python3 -c 'import json, sys; print(json.dumps({"tag_name": sys.argv[1], "target_commitish": sys.argv[2],
  "name": "pv " + sys.argv[1][1:], "body": open("out/dist/NOTES.md").read(), "prerelease": sys.argv[3] == "true"}))' \
  "$tag" "$commit" "$pre")
# HOST API UPLOAD AUTH: create the release, then attach each file
publish() {
  local id
  id=$(curl -sSf -H "$4" -H 'Content-Type: application/json' -d "$body" "$2/releases" |
    python3 -c 'import json, sys; print(json.load(sys.stdin)["id"])')
  for f in "${files[@]}"; do               # Forgejo takes a form, GitHub the bytes
    if [[ $3 == *uploads.github.com* ]]; then
      curl -sSf -o /dev/null -H "$4" -H 'Content-Type: application/octet-stream' --data-binary "@$f" \
        "$3/releases/$id/assets?name=$(basename "$f")"
    else
      curl -sSf -o /dev/null -H "$4" -F "attachment=@$f" "$3/releases/$id/assets?name=$(basename "$f")"
    fi
  done
  echo "$1/releases/tag/$tag"
}
publish "$server/$repo" "$server/api/v1/repos/$repo" "$server/api/v1/repos/$repo" "Authorization: token $FORGEJO_TOKEN"
[[ -z ${GITHUB_TOKEN:-} ]] ||
  publish "https://github.com/$ghrepo" "https://api.github.com/repos/$ghrepo" \
    "https://uploads.github.com/repos/$ghrepo" "Authorization: Bearer $GITHUB_TOKEN"
