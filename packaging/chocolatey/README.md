# AI-Z on Chocolatey

The [Release workflow](../../.github/workflows/release.yml) calls [Chocolatey](../../.github/workflows/chocolatey.yml) after uploading the portable Windows ZIP to a stable GitHub release. The package keeps the existing [ai-z](https://community.chocolatey.org/packages/ai-z) ID and pins the versioned ZIP and its SHA-256 digest from GitHub.

The package depends on `vcredist140` so the existing 0.5.0 ZIP works on machines without the Visual C++ runtime. Future ZIPs and installers also include the runtime DLLs from CMake's install step.

A Windows runner installs the runtime from the community feed, installs the local AI-Z package, checks `ai-z --version` on PATH and uninstalls AI-Z. A separate job checks the exact package version before submitting it for moderation. Only the push step receives the repository Actions secret `CHOCOLATEY_API_KEY`.

Release reruns preserve published downloads so their checksums stay valid. If one filename in a pair is missing, the workflow restores it from the existing download. Publish a new version to change the binaries. Both manual and automatic Release runs use the GitHub release's draft and prerelease flags to decide whether to call Chocolatey.

## Submit an existing release

1. Open **Actions → Chocolatey → Run workflow** on the default branch.
2. Enter a published stable tag such as `v0.5.0`. Leave **Submit the tested package** unchecked for a test run. The workflow saves the package as the `chocolatey-package` artifact.
3. To submit that version for [moderation](https://docs.chocolatey.org/en-us/community-repository/moderation/), run the workflow with the checkbox selected. If Chocolatey already has the version, the workflow skips submission. A failed lookup stops the job.

Pull requests that change the packaging or release workflows test the latest stable release and skip submission.
