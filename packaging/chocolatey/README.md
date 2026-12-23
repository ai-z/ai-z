# AI-Z on Chocolatey

The [Release workflow](../../.github/workflows/release.yml) calls [Chocolatey](../../.github/workflows/chocolatey.yml) after uploading the portable Windows ZIP to a stable GitHub release. The package keeps the existing [ai-z](https://community.chocolatey.org/packages/ai-z) ID and pins the versioned ZIP and its SHA-256 digest from GitHub.

A Windows runner packs the templates, installs the local package, checks `ai-z --version` on PATH and uninstalls it. A separate job submits the tested package for moderation. Only the push step receives the repository Actions secret `CHOCOLATEY_API_KEY`.

## Submit an existing release

1. Open **Actions → Chocolatey → Run workflow** on the default branch.
2. Enter a published stable tag such as `v0.5.0`. Leave **Submit the tested package** unchecked for a test run. The workflow saves the package as the `chocolatey-package` artifact.
3. To submit that version for [moderation](https://docs.chocolatey.org/en-us/community-repository/moderation/), run the workflow with the checkbox selected. Check the package page for an existing submission first.

Pull requests that change the packaging or release workflows test the latest stable release and skip submission.
