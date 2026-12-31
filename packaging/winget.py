"""Prepare AI-Z WinGet manifests or check for an existing submission. Never publishes."""

import json
import os
from pathlib import Path
import re
import sys
from tempfile import TemporaryDirectory

from release import digest, gh

PACKAGE = "AI-Z.AI-Z"
UPSTREAM = "microsoft/winget-pkgs"
ROOT = "manifests/a/AI-Z/AI-Z"


def version_for(tag):
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        raise ValueError("Expected a vX.Y.Z tag")
    # Earlier installers predate the Windows 11 minimum in this manifest.
    if tuple(map(int, tag[1:].split("."))) < (0, 5, 1):
        raise ValueError("Expected AI-Z v0.5.1 or later")
    return tag[1:]


def build(tag, output):
    endpoint = f"tags/{tag}" if tag else "latest"
    if tag:
        version_for(tag)
    release = json.loads(gh("api", f"repos/ai-z/ai-z/releases/{endpoint}"))
    if release["draft"] or release["prerelease"] or (tag and release["tag_name"] != tag):
        raise ValueError("Expected a published stable AI-Z release matching the requested tag")
    tag = release["tag_name"]
    version = version_for(tag)
    name = f"ai-z-{tag}-windows-x64-setup.exe"
    assets = [a for a in release["assets"] if a["name"] == name and a["state"] == "uploaded"]
    if len(assets) != 1 or not assets[0]["size"]:
        raise ValueError(f"Expected one nonempty {name}")
    with TemporaryDirectory() as tmp:
        installer = Path(tmp) / name
        gh("release", "download", tag, "--repo", "ai-z/ai-z", "--pattern", name, "--output", str(installer))
        checksum = digest(installer)
        if checksum != assets[0]["digest"] or installer.stat().st_size != assets[0]["size"]:
            raise ValueError(f"Release digest or size mismatch for {name}")

    output.mkdir(parents=True, exist_ok=True)
    for filename in (f"{PACKAGE}.yaml", f"{PACKAGE}.installer.yaml", f"{PACKAGE}.locale.en-US.yaml"):
        template = Path(__file__).with_name("winget") / (filename + ".in")
        text = template.read_text(encoding="utf-8").replace("@VERSION@", version)
        (output / filename).write_text(text.replace("@SHA256@", checksum.removeprefix("sha256:").upper()), encoding="utf-8")
    return version


def submitted(version):
    entries = json.loads(gh("api", f"repos/{UPSTREAM}/contents/{ROOT}"))
    if any(item["name"] == version for item in entries):
        return True

    # Check paths so that a pending 0.5.10 never suppresses 0.5.1.
    query = f'repo:{UPSTREAM} is:pr is:open in:title "{PACKAGE}"'
    result = json.loads(gh("api", "-X", "GET", "search/issues", "-f", f"q={query}", "-F", "per_page=100"))
    if result["incomplete_results"] or result["total_count"] != len(result["items"]):
        raise ValueError("Incomplete WinGet pull request search")
    for pr in result["items"]:
        files = json.loads(gh("api", f"repos/{UPSTREAM}/pulls/{pr['number']}/files"))
        if any(file["filename"].startswith(f"{ROOT}/{version}/") for file in files):
            return True
    return False


if __name__ == "__main__":
    tag = os.environ.get("TAG", "")
    if sys.argv[1] == "build":
        print("version=" + build(tag, Path("build/winget")))
    elif sys.argv[1] == "check":
        print("already_submitted=" + str(submitted(version_for(tag))).lower())
    else:
        sys.exit("Expected build or check")
