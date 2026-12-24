#!/usr/bin/env bash
# Shared by the build and signing steps. A tag push targets every series.
series_targets=()
for target in jammy:22.04 noble:24.04 resolute:26.04; do
  if [[ ${PPA_SERIES:-all} == all || ${PPA_SERIES:-} == "${target%:*}" ]]; then
    series_targets+=("$target")
  fi
done

if (( ${#series_targets[@]} == 0 )); then
  echo "Unknown Ubuntu series: $PPA_SERIES" >&2
  exit 1
fi
