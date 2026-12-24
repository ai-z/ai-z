#!/usr/bin/env bash
# Always validate the complete set before making the first real upload.
set -euo pipefail
source "$(dirname "$0")/series.sh"

dir=${1:?Usage: sign-source.sh source-directory [--publish]}
if (( $# > 2 )) || [[ -n ${2:-} && $2 != --publish ]]; then
  echo "Unexpected argument" >&2
  exit 1
fi
: "${GPG_PRIVATE_KEY:?Missing signing subkey}" "${GPG_PASSPHRASE:?Missing passphrase}"
if [[ ! ${GPG_FINGERPRINT:-} =~ ^[0-9A-Fa-f]{40}$ || ! ${PPA:-} =~ ^[a-z0-9.+-]+/[a-z0-9.+-]+$ ]]; then
  echo "Expected a full OpenPGP fingerprint and an owner/ppa destination" >&2
  exit 1
fi
shopt -s nullglob
changes=()
for target in "${series_targets[@]}"; do
  series=${target%:*}
  files=("$dir/$series"/*_source.changes)
  if (( ${#files[@]} != 1 )) || ! grep -Fxq "Distribution: $series" "${files[0]}"; then
    echo "Expected one source package targeting $series" >&2
    exit 1
  fi
  changes+=("${files[0]}")
done

GNUPGHOME=$(mktemp -d)
export GNUPGHOME
trap 'gpgconf --kill gpg-agent; rm -r -- "$GNUPGHOME"' EXIT
gpg --batch --import <<< "$GPG_PRIVATE_KEY"
unset GPG_PRIVATE_KEY
primary=$(gpg --batch --with-colons --list-secret-keys | awk -F: '$1 == "fpr" {print $10; exit}')
if [[ $primary != "${GPG_FINGERPRINT^^}" ]]; then
  echo "The signing key does not match the configured primary fingerprint" >&2
  exit 1
fi
# Limit owner trust to the configured key in this temporary keyring.
printf '%s:6:\n' "$primary" | gpg --batch --import-ownertrust

# debsign invokes GPG separately for the .dsc, .buildinfo and .changes files.
# Pass the secret on a separate descriptor, keeping arguments and files clean.
cat > "$GNUPGHOME/sign" <<'SIGN'
#!/usr/bin/env bash
exec gpg --batch --pinentry-mode loopback --passphrase-fd 3 "$@" 3<<< "$GPG_PASSPHRASE"
SIGN
chmod 700 "$GNUPGHOME/sign"
debsign --no-conf -p"$GNUPGHOME/sign" -k"$GPG_FINGERPRINT" "${changes[@]}"
unset GPG_PASSPHRASE
for file in "${changes[@]}"; do
  gpg --batch --verify "${file%.changes}.buildinfo"
  dput -s "ppa:$PPA" "$file"
done

if [[ ${2:-} == --publish ]]; then
  for file in "${changes[@]}"; do
    dput "ppa:$PPA" "$file"
  done
fi
