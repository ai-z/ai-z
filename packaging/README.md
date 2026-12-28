# Releasing AI-Z

Push a numeric tag such as `v0.5.1`. [Release](../.github/workflows/release.yml) resolves the tag to one commit and runs the Windows, Linux and Python builds against it. The native jobs run CTest and exercise the extracted portable packages. Python tests run on manylinux wheels and on an installation built from the source archive.

After all builds pass, the publisher uploads to a draft, checks the GitHub SHA-256 digests and verifies that every stable download name matches its versioned file. A new stable release includes the Windows ZIP and installer, the Linux archive and Debian package, the Python source archive and all supported wheels. [Chocolatey](chocolatey/README.md) runs only for a published stable release.

- To resume after interruption, rerun **Release** for the same tag. The workflow records the commit and expected SHA-256 digests in a hidden draft comment before uploading. It checks existing uploads against that record, restores missing aliases from their verified partners and can use rebuilt files for missing packages. Keep the comment intact until publication. Drafts created by maintainers stay private. Existing prereleases retain their status.
- Use **Release → Run workflow** on the default branch to backfill an existing tag. Leave the installer enabled for a new release or to repair installer downloads.
- To replace an uploaded file, issue a new version. A digest mismatch stops publication. Check the draft and the failed job before retrying.
- **Python Wheels → Run workflow** with **Publish built distributions to PyPI** selected is the separate, manual PyPI path. Select the intended release tag. Branch and pull request builds only produce artifacts.

Run `python3 -B packaging/test_release.py` to rehearse release creation and recovery locally. The tests use a fake GitHub client. [Launchpad](launchpad/README.md) and [APT](apt/README.md) have their own tag workflows.
