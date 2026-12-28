#!/usr/bin/env bash
# Run from the repository root after the x64-linux vcpkg release build.
set -euo pipefail
export LC_ALL=C
umask 022

build=${1:?Usage: portable.sh build-directory output-directory}
out=${2:?Missing output directory}
name=ai-z-linux-amd64
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
stage="$work/$name"
mkdir -p "$stage/licenses" "$out"

# Reject new link-time dependencies or a newer runtime than the guide promises.
# Driver libraries must stay optional, and curl is linked statically by vcpkg.
tools=(ai-z)
# The release workflow can also package tags predating the driver helper.
if [[ -f src/aiz/platform/linux/metrics/probe_main.cpp ]]; then
  tools+=(ai-z-probe)
fi
for tool in "${tools[@]}"; do
  elf=$(objdump -p "$build/$tool")
  if [[ $elf != *"file format elf64-x86-64"* ]]; then
    echo "Expected a Linux x86-64 executable" >&2
    exit 1
  fi
  while read -r lib; do
    case "$lib" in
      libc.so.6|libm.so.6|libstdc++.so.6|libgcc_s.so.1|ld-linux-x86-64.so.2) ;;
      *) echo "Unexpected portable dependency: $lib" >&2; exit 1 ;;
    esac
  done < <(awk '$1 == "NEEDED" { print $2 }' <<< "$elf")
  for limit in GLIBC_2.34 GLIBCXX_3.4.30 CXXABI_1.3.13; do
    required=$(awk -v prefix="${limit%_*}_" 'index($NF, prefix) == 1 { print $NF }' <<< "$elf" | sort -V | tail -1)
    if [[ -n $required ]] && ! dpkg --compare-versions "${required#*_}" le "${limit#*_}"; then
      echo "Portable build requires $required, expected at most $limit" >&2
      exit 1
    fi
  done

  install -m755 "$build/$tool" "$stage/$tool"
done
install -m644 LICENSE "$stage/LICENSE"
if [[ -d third_party/ftxui ]]; then
  install -m644 third_party/ftxui/LICENSE "$stage/licenses/ftxui-bundled"
fi
if [[ -d third_party/level_zero ]]; then
  install -m644 third_party/level_zero/LICENSE "$stage/licenses/level-zero"
fi
install -m644 third_party/onnxruntime/LICENSE.onnxruntime "$stage/licenses/onnxruntime"
share="$build/vcpkg_installed/x64-linux/share"
if [[ ! -f $share/curl/copyright ]]; then
  echo "Missing vcpkg license notices in $share" >&2
  exit 1
fi
for notice in "$share"/*/copyright; do
  port=$(basename "$(dirname "$notice")")
  install -m644 "$notice" "$stage/licenses/$port"
done

archive="$out/$name.tar.gz"
tar --owner=0 --group=0 -czf "$archive" -C "$work" "$name"

# Exercise the archive as an end user, away from the source and build trees.
mkdir "$work/test"
tar -xzf "$archive" -C "$work/test"
(
  cd "$work/test"
  export HOME="$PWD"
  "./$name/ai-z" --version
  "./$name/ai-z" --snapshot | python3 -c 'import json, sys; assert isinstance(json.load(sys.stdin)["devices"], list)'
)
