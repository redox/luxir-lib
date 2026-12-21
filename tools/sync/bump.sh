#!/usr/bin/env bash
# Move the upstream pin to <ref>: check out the submodule there (nested submodules and
# fetched sources too), rewrite sync/upstream.env (commit, version, date, dev image key),
# carry the version into vcpkg.json and the luxir-lib port, and refresh vcpkg/ports.
# Stages nothing and commits nothing: the upstream-sync skill reviews, fixes and commits.
#
#   tools/lx sync bump <ref>             # e.g. origin/main, a tag, a commit
#   tools/lx sync bump --dry-run <ref>   # print what would change
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
cd "$ROOT"

dry=0
if [[ ${1:-} == --dry-run ]]; then dry=1; shift; fi
ref=${1:-}
[[ -n $ref ]] || { echo "usage: tools/lx sync bump [--dry-run] <ref>" >&2; exit 2; }

if [[ -n $(git -C upstream status --porcelain --untracked-files=no) ]]; then
  echo "bump: upstream/ has local changes; luxir-lib never modifies upstream (reset it first)" >&2
  exit 1
fi
old=$(sed -n 's/^UPSTREAM_COMMIT=//p' sync/upstream.env)
git -C upstream fetch -q origin
new=$(git -C upstream rev-parse "$ref^{commit}")
version=$(git -C upstream show "$new:CMakeLists.txt" | sed -n 's/^project(Luxir VERSION \([0-9.]*\)).*/\1/p')
[[ -n $version ]] || { echo "bump: no 'project(Luxir VERSION x.y.z)' in upstream CMakeLists.txt at $new" >&2; exit 1; }
behind=$(git -C upstream rev-list --count "$old..$new")
echo "bump: ${old:0:10} -> ${new:0:10} ($behind commits), version $version"
if [[ $dry -eq 1 ]]; then
  echo "bump: dry run, nothing changed"
  exit 0
fi

git -C upstream checkout -q --detach "$new"
git -C upstream submodule update --init --recursive -q
# fetch_sources.sh keeps an existing FastPFOR clone; re-clone when the pinned tag moved.
tag=$(sed -n 's/^FASTPFOR_TAG=\([^ ]*\).*/\1/p' upstream/deps/fetch_sources.sh)
if [[ -d upstream/deps/FastPFOR/.git ]] && \
   [[ $(git -C upstream/deps/FastPFOR describe --tags --exact-match 2>/dev/null || true) != "$tag" ]]; then
  rm -rf upstream/deps/FastPFOR
fi
bash upstream/deps/fetch_sources.sh > /dev/null
key=$(python3 upstream/tools/benchmarks/deps-key.py upstream)

python3 - "$new" "$version" "$(date +%F)" "$key" <<'EOF'
import json, re, sys
from pathlib import Path
commit, version, date, key = sys.argv[1:]
env = Path("sync/upstream.env")
text = env.read_text()
for k, v in {"UPSTREAM_COMMIT": commit, "UPSTREAM_VERSION": version,
             "UPSTREAM_SYNCED": date, "DEV_IMAGE_KEY": key}.items():
    text, n = re.subn(rf"^{k}=.*$", f"{k}={v}", text, flags=re.M)
    if n != 1:
        sys.exit(f"bump: {k} missing from sync/upstream.env")
env.write_text(text)
for path, field in (("vcpkg.json", "version-string"), ("vcpkg/ports/luxir-lib/vcpkg.json", "version")):
    p = Path(path)
    d = json.loads(p.read_text())
    d[field] = version
    p.write_text(json.dumps(d, indent=2) + "\n")
EOF
python3 tools/sync/ports.py

cat <<EOF
bump: pinned ${new:0:10} (v$version, image key ${key:0:12}). Next, per .agent/skills/upstream-sync:
  tools/lx sync report $old $new --no-fetch   # what changed, sorted by impact
  tools/lx check                              # stale exclusions, mirrors, deps
  tools/lx image pull && tools/lx test all    # build and every suite on the new pin
EOF
