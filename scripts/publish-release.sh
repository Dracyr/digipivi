#!/usr/bin/env bash
# Publish out/dist (scripts/dist.sh) as a Forgejo release of TAG, which must be v<version>.
# Usage: FORGEJO_TOKEN=... scripts/publish-release.sh TAG SERVER REPO
#   e.g. scripts/publish-release.sh v0.10 https://git.pv.wtf pv/digipivi
set -euo pipefail
cd "$(dirname "$0")/.."
tag=$1 server=$2 repo=$3
ver=$(python3 -c 'import json; print(json.load(open("mods/dulcarnon/mod.json"))["version"])')
[[ $tag == "v$ver" ]] || { echo "tag $tag is not v$ver (mods/dulcarnon/mod.json)" >&2; exit 2; }
for f in out/dist/*; do
  case $f in *.elemod|*/SHA256SUMS|*/NOTES.md|*/RESOURCES.md|*/resources.json) ;; *) echo "refusing to publish $f" >&2; exit 2 ;; esac
done
api=$server/api/v1/repos/$repo auth="Authorization: token $FORGEJO_TOKEN"
body=$(python3 -c 'import json, sys; print(json.dumps({"tag_name": sys.argv[1], "name": "pv " + sys.argv[2],
  "body": open("out/dist/NOTES.md").read()}))' "$tag" "$ver")
id=$(curl -sSf -H "$auth" -H 'Content-Type: application/json' -d "$body" "$api/releases" |
  python3 -c 'import json, sys; print(json.load(sys.stdin)["id"])')
for f in out/dist/*.elemod out/dist/SHA256SUMS out/dist/RESOURCES.md out/dist/resources.json; do
  curl -sSf -o /dev/null -H "$auth" -F "attachment=@$f" "$api/releases/$id/assets?name=$(basename "$f")"
done
echo "$server/$repo/releases/tag/$tag"
