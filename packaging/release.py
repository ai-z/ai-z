"""Stage one tested tag, repair interrupted uploads and publish complete releases."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory


def gh(*args):
    return subprocess.check_output(["gh", *args], text=True)


def api(path, *args):
    response = gh("api", f"repos/{os.environ['GITHUB_REPOSITORY']}/{path}", *args)
    return json.loads(response) if response else None


def tag_commit(tag):
    # Query the exact tag, including annotated tags. Never fall back to a branch.
    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag, re.ASCII):
        raise ValueError("Expected an existing vX.Y.Z tag")
    obj = api(f"git/ref/tags/{tag}")["object"]
    while obj["type"] == "tag":
        obj = api(f"git/tags/{obj['sha']}")["object"]
    if obj["type"] != "commit":
        raise ValueError(f"{tag} does not identify a commit")
    return obj["sha"]


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return "sha256:" + sha.hexdigest()


def packages(dist, tag, installer):
    # A stable alias always comes from the exact same file as the versioned name.
    native = {
        "windows-x64.zip": "release-windows",
        "linux-amd64.deb": "release-linux",
        "linux-amd64.tar.gz": "release-linux",
    }
    if installer:
        native["windows-x64-setup.exe"] = "release-windows-installer"
    for suffix, directory in native.items():
        yield dist / directory / f"ai-z-{tag}-{suffix}", f"ai-z-{suffix}"

    version = tag[1:]
    yield dist / "python-sdist" / f"ai_z-{version}.tar.gz", None
    wheels = dist / "python-wheels"
    # Releases through 0.5.0 targeted Python 3.9–3.12.
    last_minor = 12 if tuple(map(int, version.split("."))) < (0, 5, 1) else 14
    for minor in range(9, last_minor + 1):
        abi = f"cp3{minor}"
        matches = list(wheels.glob(f"ai_z-{version}-{abi}-{abi}-manylinux*x86_64.whl"))
        if len(matches) != 1:
            raise ValueError(f"Expected one {abi} wheel for {tag}, found {matches}")
        yield matches[0], None


def find_release(tag):
    # The public tag endpoint omits drafts.
    pages = api("releases?per_page=100", "--paginate", "--slurp")
    matching = [item for page in pages for item in page if item["tag_name"] == tag]
    if len(matching) > 1:
        raise ValueError(f"Multiple releases for {tag}")
    return matching[0] if matching else None


def uploaded(release):
    return {asset["name"]: asset for asset in release["assets"] if asset["state"] == "uploaded"}


def stage(tag, release, files):
    existing = uploaded(release)
    expected = {}
    repo = os.environ["GITHUB_REPOSITORY"]
    for path, alias in files:
        names = [path.name, alias] if alias else [path.name]
        saved = [existing[name] for name in names if name in existing]
        checksum = saved[0]["digest"] if saved else digest(path)
        if not checksum or any(item["size"] == 0 or item["digest"] != checksum for item in saved):
            raise ValueError(f"Invalid or inconsistent published digests for {names}")
        expected.update(dict.fromkeys(names, checksum))
        for name in names:
            if name in existing:
                continue
            # Only remove the exact placeholder ID left by a failed upload.
            for item in release["assets"]:
                if item["name"] == name and item["state"] == "starter" and item["size"] == 0:
                    api(f"releases/assets/{item['id']}", "--method", "DELETE")
            with TemporaryDirectory() as directory:
                target = Path(directory) / name
                if saved:
                    # A rebuild of the same SHA may have different bytes. Recover
                    # the missing partner from the published file pinned by clients.
                    gh("release", "download", tag, "--repo", repo, "--pattern", saved[0]["name"],
                       "--output", str(target))
                    if digest(target) != checksum:
                        raise ValueError(f"Download digest mismatch for {name}")
                else:
                    shutil.copyfile(path, target)
                gh("release", "upload", tag, "--repo", repo, str(target))
    return expected


def publish(tag, sha, dist, installer):
    files = list(packages(dist, tag, installer))
    for path, _ in files:
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f"Missing or empty artifact {path}")
    if tag_commit(tag) != sha:
        raise ValueError(f"{tag} moved during the build")

    release = find_release(tag)
    marker = f"<!-- ai-z release {sha} -->"
    if not release:
        if not installer:
            raise ValueError("New releases require the installer linked from the README")
        release = api("releases", "-f", f"tag_name={tag}", "-f", f"target_commitish={sha}",
                      "-f", f"name=AI-Z {tag[1:]}", "-F", "draft=true", "-f", f"body={marker}",
                      "-F", "generate_release_notes=true")
    expected = stage(tag, release, files)
    endpoint = f"releases/{release['id']}"
    release = api(endpoint)
    assets = uploaded(release)
    for name, checksum in expected.items():
        if assets.get(name, {}).get("digest") != checksum:
            raise ValueError(f"Missing upload or digest mismatch for {name}")
    if tag_commit(tag) != sha or release["tag_name"] != tag:
        raise ValueError(f"{tag} moved during upload")

    # A manual draft remains private. Only finish a draft created for this SHA.
    body = release["body"] or ""
    if release["draft"] and marker in body:
        if not installer:
            raise ValueError("Finish staging the installer before publishing")
        notes = body.replace(marker, "").strip()
        release = api(endpoint, "--method", "PATCH", "-F", "draft=false", "-f", f"body={notes}")
    stable = not release["draft"] and not release["prerelease"]
    if stable and not installer:
        alias = assets.get("ai-z-windows-x64-setup.exe", {})
        versioned = assets.get(f"ai-z-{tag}-windows-x64-setup.exe", {})
        if not alias.get("digest") or alias["digest"] != versioned.get("digest"):
            raise ValueError("Run with the installer enabled to verify a complete stable release")
    return stable


if __name__ == "__main__":
    tag = os.environ["TAG"]
    if sys.argv[1] == "resolve":
        sha = tag_commit(tag)
        if os.environ["GITHUB_EVENT_NAME"] == "push" and sha != os.environ["GITHUB_SHA"]:
            raise ValueError(f"{tag} no longer points at the pushed commit")
        print(f"sha={sha}")
        print(f"tag={tag}")
    elif sys.argv[1] == "publish":
        stable = publish(tag, os.environ["SOURCE_SHA"], Path("dist"), os.environ["INSTALLER"] == "true")
        print(f"stable={str(stable).lower()}")
    else:
        sys.exit("Expected resolve or publish")
