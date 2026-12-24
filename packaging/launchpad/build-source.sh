#!/usr/bin/env bash
# Build the selected source packages from tracked release files only.
set -euo pipefail
source "$(dirname "$0")/series.sh"

tag=${1:?Usage: build-source.sh vX.Y.Z output-directory}
output=${2:?Missing output directory}
if [[ ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  echo "Expected a stable release tag (vX.Y.Z)" >&2
  exit 1
fi
commit=$(git rev-parse --verify "refs/tags/$tag^{commit}")
version=${tag#v}
tree=ai-z-$version
export DEBFULLNAME=${DEBFULLNAME:-AI-Z Team}
export DEBEMAIL=${DEBEMAIL:-team@ai-z.org}

mkdir "$output"
output=$(realpath "$output")
orig="ai-z_${version}.orig.tar.gz"
git archive --format=tar --prefix="$tree/" "$commit" -- . ':(exclude)debian' |
  gzip -n > "$output/$orig"

build_series() {
  local series=$1 release=$2
  local dir="$output/$series" debver="$version-1~ubuntu$release.1"
  mkdir "$dir"
  cp "$output/$orig" "$dir/"
  tar -xzf "$dir/$orig" -C "$dir"
  git archive "$commit" debian | tar -xf - -C "$dir/$tree"
  (
    cd "$dir/$tree"
    dch --distribution "$series" --force-distribution --newversion "$debver" \
      "Release $version for $series."
    # Fresh archive, source only. Launchpad installs the binary build dependencies.
    dpkg-buildpackage -S -sa --no-sign --no-check-builddeps --no-pre-clean
  )
  test -s "$dir/ai-z_${debver}_source.changes"
  dpkg-source -x "$dir/ai-z_${debver}.dsc" "$dir/check"
  local changelog="$dir/check/debian/changelog"
  test "$(dpkg-parsechangelog -l"$changelog" -S Distribution)" = "$series"
  test "$(dpkg-parsechangelog -l"$changelog" -S Version)" = "$debver"
}

for target in "${series_targets[@]}"; do
  build_series "${target%:*}" "${target#*:}"
done
