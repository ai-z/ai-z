# Launchpad PPA

[AI-Z Stable](https://launchpad.net/~ai-z/+archive/ubuntu/stable) accepts signed
Debian source packages. The workflow targets Ubuntu 22.04 (Jammy), 24.04
(Noble) and 26.04 (Resolute). Launchpad builds the binaries for each release.

## Run the workflow

- Pull requests affecting packaged code, dependencies or packaging build and
  install the proposed commit on all three Ubuntu releases. A temporary local
  tag exercises the source archive without signing, pushing a tag or uploading.
- Pushing a stable `vX.Y.Z` tag signs, checks and uploads all three packages.
- For an existing tag, open **Actions → Upload to Launchpad PPA → Run workflow**.
  Select `master`, enter the tag and choose **series**. The default is `all`.
  To add Ubuntu 26.04 to `v0.5.0`, choose `resolute` so the published Jammy
  and Noble packages are skipped. Leave **publish** unchecked for a dry run.
  Check it to submit the selected packages.

A dry run signs the selected packages and simulates each upload with `dput -s`.
A live run completes all simulations before the first upload. Check the
[archive](https://launchpad.net/~ai-z/+archive/ubuntu/stable/+packages)
before retrying a failed upload. Launchpad rejects duplicate versions. For a
packaging correction, increment the final revision in `build-source.sh` and
keep the original upstream tarball unchanged.

## Test locally

Run from the repository root on Ubuntu with `git`, `devscripts`, `dpkg-dev`,
`dput` and `gnupg` installed. Choose a new output directory.

```bash
work=$(mktemp -d)
export PPA_SERIES=resolute
packaging/launchpad/build-source.sh v0.5.0 "$work/sources"
```

Keep `PPA_SERIES` set to the same value for building and signing. Unset it
or use `all` for every supported release. Both steps use `series.sh` to
select the target distributions.

The script packages the tracked files at the tag, using one upstream tarball
for all releases. Each series gets its own copy of the tag's `debian/` tree,
a new changelog entry and a test extraction in `$work/sources/<series>/check`.
For a binary build with the listed build dependencies installed, run
`dpkg-buildpackage -b -us -uc` inside the matching extracted tree.

The signing step is separate. With the signing environment below loaded,
`packaging/launchpad/sign-source.sh "$work/sources"` signs the files in place
and simulates the selected uploads. It requires an explicit `--publish` for a live
upload. Start with a fresh build for another test.

## GitHub configuration

Use the `launchpad` GitHub Actions environment. Restrict deployment to the
`master` branch and release tags matching `v[0-9]*.[0-9]*.[0-9]*`. The workflow
also checks for a stable `vX.Y.Z` tag. Keep the following secrets in this
environment.

| Environment secret | Purpose |
| --- | --- |
| `LAUNCHPAD_PPA` | Public destination `ai-z/stable` (script variable `PPA`) |
| `LAUNCHPAD_GPG_FINGERPRINT` | Full primary fingerprint validated on the uploader's Launchpad account (`GPG_FINGERPRINT`) |
| `LAUNCHPAD_GPG_PRIVATE_KEY` | ASCII-armored export of the signing subkey only (`GPG_PRIVATE_KEY`) |
| `LAUNCHPAD_GPG_PASSPHRASE` | Separate passphrase protecting that export (`GPG_PASSPHRASE`) |
| `DEBFULLNAME`, `DEBEMAIL` | Uploader's name and registered email for the public changelog |

Keep the primary and decryption keys offline from CI. The workflow imports
the signing subkey into a temporary keyring and removes it on exit. The
[standard Ubuntu dput target](https://ubuntu.com/docs/launchpad/user/how-to/packaging/ppa-package-upload/)
uses anonymous FTP for public PPA uploads. Launchpad authenticates the signed
source files. No SSH key or Launchpad access token is required.
