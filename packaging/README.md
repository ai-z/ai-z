# Releasing AI-Z

Push a numeric tag such as `v0.5.1`. [Release](../.github/workflows/release.yml) resolves the tag to one commit and runs the Windows, Linux and Python builds against it. The native jobs run CTest and exercise the extracted portable packages. Python tests run on manylinux wheels and on an installation built from the source archive.

After all builds pass, the publisher uploads to a draft, checks the GitHub SHA-256 digests and verifies that every stable download name matches its versioned file. A new stable release includes the Windows ZIP and installer, the Linux archive and Debian package, the Python source archive and all supported wheels. [Chocolatey](chocolatey/README.md) runs only for a published stable release.

- To resume after interruption, rerun **Release** for the same tag. The workflow records the commit and expected SHA-256 digests in a hidden draft comment before uploading. It checks existing uploads against that record, restores missing aliases from their verified partners and can use rebuilt files for missing packages. Keep the comment intact until publication. Drafts created by maintainers stay private. Existing prereleases retain their status.
- Use **Release → Run workflow** on the default branch to backfill an existing tag. Leave the installer enabled for a new release or to repair installer downloads.
- To replace an uploaded file, issue a new version. A digest mismatch stops publication. Check the draft and the failed job before retrying.
- **Python Wheels → Run workflow** with **Publish built distributions to PyPI** selected is the separate, manual PyPI path. Select the intended release tag. Branch and pull request builds only produce artifacts.

Run `python3 -B packaging/test_release.py` to rehearse release creation and recovery locally. Run `python3 -B packaging/test_winget.py` to check WinGet packaging and duplicate detection. The tests use a fake GitHub client. [Launchpad](launchpad/README.md) and [APT](apt/README.md) have their own tag workflows.

## WinGet

[WinGet](../.github/workflows/winget.yml) prepares `AI-Z.AI-Z` for Windows 11 x64. It downloads the versioned installer from a published stable AI-Z release, verifies its size and SHA-256 against GitHub, and runs `winget validate`. The three YAML files are available in the `winget-manifests` artifact. Pull requests test the latest stable release and cannot submit.

To prepare an existing release, run **Actions → WinGet → Run workflow** on the default branch with a tag such as `v0.5.1`. Leave **Open a version update PR** unchecked for a dry run. To generate the same files locally with the GitHub CLI installed, run

```sh
TAG=v0.5.1 python3 -B packaging/winget.py build
```

The files go to `build/winget/`. Version 0.5.1 is the first installer with the Windows 11 minimum used by these manifests.

### Enabling submission

1. Restrict the `winget` GitHub environment to the default branch and stable release tags. Store a [WinGet Create token](https://github.com/microsoft/winget-create/blob/main/doc/token.md) with the `public_repo` scope there as `WINGET_CREATE_GITHUB_TOKEN`. Only the submission step reads it.
2. For a single update, run **WinGet** on the default branch with **Open a version update PR** checked.
3. For automatic updates, set the repository variable `WINGET_AUTO_SUBMIT` to `true`. The [Release workflow](../.github/workflows/release.yml) calls WinGet after a tag push or release event has produced a verified stable release. With the variable unset, it only prepares the artifact. Manual **Release** runs skip WinGet.

The submission job checks for the version in the catalog repository and in pending AI-Z pull requests. If the version already exists, the job skips it. A failed lookup stops submission. WinGet Create opens a pull request for [community review](https://github.com/microsoft/winget-pkgs/blob/master/doc/Moderation.md).
