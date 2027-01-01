# Copyright (c) 2026-2027 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later
"""Publish the validated Debian and Ubuntu packages from the current CircleCI workspace."""

from datetime import datetime, timezone
import json
import os
import re
from pathlib import Path
import subprocess
from urllib.error import HTTPError
from urllib.parse import quote
from urllib.request import Request, urlopen

REPO = "F4FXL/DStarGateway"
TAG = "development"
TITLE = "DStarGateway – Development Build"
SUITES = ("trixie", "forky", "noble", "resolute")
ARCHES = ("amd64", "arm64", "armhf")


def managed_asset(name):
    # Also retire the two fixed names from the original amd64 prerelease.
    if name in {f"dstargateway_{suite}_amd64.deb" for suite in ("trixie", "forky")}:
        return True
    match = re.fullmatch(
        r"dstargateway_[0-9.]+-pre[0-9]+-git[0-9a-f]{8}-[0-9]+_([a-z0-9-]+)_([a-z0-9-]+)\.deb",
        name)
    return match is not None and match[1] in SUITES and match[2] in ARCHES


def github(method, path, data=None):
    upload = isinstance(data, bytes)
    host = "uploads.github.com" if upload else "api.github.com"
    headers = {"Authorization": "Bearer " + os.environ["DGW_RELEASE_TOKEN"]}
    if upload:
        headers["Content-Type"] = "application/octet-stream"
    elif data is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(data).encode()
    request = Request(f"https://{host}/repos/{REPO}/{path}", data, headers, method=method)
    with urlopen(request, timeout=90) as response:
        return json.loads(response.read()) if response.status != 204 else None


def lookup(path):
    try:
        return github("GET", path)
    except HTTPError as error:
        if error.code != 404:
            raise
        return None


def package_field(package, key):
    return subprocess.check_output(["dpkg-deb", "-f", package, key], text=True).strip()


def packages(root=Path("/tmp/packages")):
    files = {}
    versions = set()
    for suite in SUITES:
        for arch in ARCHES:
            package, = (root / suite / arch).glob("dstargateway_*.deb")
            version = package_field(package, "Version")
            if (package_field(package, "Package") != "dstargateway" or
                    package_field(package, "Architecture") != arch):
                raise ValueError(f"Unexpected package or architecture in {package}")
            if package.name != f"dstargateway_{version}_{arch}.deb":
                raise ValueError(f"Unexpected filename in {package}")
            versions.add(version)
            # Only GitHub assets share one directory across distributions.
            # GitHub can rewrite special characters. Keep the Debian version
            # intact inside the package and use a portable download name.
            asset_version = version.replace("~", "-").replace("+", "-")
            files[f"dstargateway_{asset_version}_{suite}_{arch}.deb"] = package.read_bytes()
    if len(versions) != 1:
        raise ValueError("Debian package versions differ")
    return files, versions.pop()


def check_tag(tag, sha):
    # Peel annotated tags as well as accepting lightweight tags.
    obj = github("GET", "git/ref/tags/" + tag)["object"]
    while obj["type"] == "tag":
        obj = github("GET", "git/tags/" + obj["sha"])["object"]
    if obj["type"] != "commit" or obj["sha"] != sha:
        raise RuntimeError("Release tag no longer points to the built commit")


def publish_tag(tag, sha, files, version):
    if version != tag[1:] + "-1~dgw1":
        raise ValueError("Package version does not match the release tag")
    check_tag(tag, sha)
    release = lookup("releases/tags/" + tag)
    if release:
        names = {a["name"] for a in release["assets"] if a["state"] == "uploaded"}
        if not release["prerelease"] and files.keys() <= names:
            print("Already published", tag)
            return
        raise RuntimeError("Refusing to overwrite an existing GitHub release")

    # Publish automatically once all uploads are complete. Never move a release tag.
    draft = github("POST", "releases", dict(tag_name=tag, target_commitish=sha,
                   name="DStarGateway " + tag, draft=True, generate_release_notes=True))
    path = f"releases/{draft['id']}"
    try:
        for name, content in files.items():
            asset = github("POST", path + "/assets?name=" + quote(name), content)
            if asset["name"] != name:
                raise RuntimeError(f"GitHub renamed {name!r} to {asset['name']!r}")
            if asset["state"] != "uploaded" or asset["size"] != len(content):
                raise RuntimeError("Incomplete upload of " + name)
        check_tag(tag, sha)
    except Exception:
        github("DELETE", path)
        raise
    github("PATCH", path, dict(draft=False, prerelease=False, make_latest="legacy"))


def publish():
    env = os.environ
    if env["CIRCLE_PROJECT_USERNAME"] + "/" + env["CIRCLE_PROJECT_REPONAME"] != REPO:
        return
    sha = env["CIRCLE_SHA1"]
    tag = env.get("CIRCLE_TAG")
    if tag:
        if re.fullmatch(r"v[0-9]+[.][0-9]+([.][0-9]+)?", tag):
            publish_tag(tag, sha, *packages())
        return
    if env.get("CIRCLE_BRANCH") != "develop":
        return
    files, version = packages()
    # Use the pipeline number embedded in the packages, not the publishing job number.
    build = re.fullmatch(r"[0-9.]+~pre([0-9]+)[+]git" + re.escape(sha[:8]) + r"-[0-9]+", version)
    if not build:
        raise ValueError("Unexpected development package version")
    if github("GET", "git/ref/heads/develop")["object"]["sha"] != sha:
        print("Skipping superseded develop build", sha)
        return

    date = datetime.now(timezone.utc).date().isoformat()
    title = f"{TITLE} #{build[1]} ({date})"
    metadata = dict(tag_name=TAG, target_commitish=sha, name=title, prerelease=True,
                    body=f"Unsigned development packages {version} built from {sha}.")
    release = lookup("releases/tags/" + TAG)
    tag = lookup("git/ref/tags/" + TAG)
    if bool(release) != bool(tag) or (tag and tag["object"]["type"] != "commit"):
        raise RuntimeError(f"Check the existing {TAG} tag and release")
    if release:
        # Accept the original fixed title and previous numbered builds only.
        pattern = re.escape(TITLE) + r"(?: #[0-9]+ \([0-9]{4}-[0-9]{2}-[0-9]{2}\))?"
        if (not release["prerelease"] or release["tag_name"] != TAG or
                not re.fullmatch(pattern, release["name"] or "")):
            raise RuntimeError("Refusing to replace an unrelated release")
    else:
        # Reuse the old prerelease. The final PATCH switches its tag only
        # after all assets are ready. Leave the old Git ref untouched.
        release = lookup("releases/tags/develop-debs")
        if release:
            old_titles = ("DStarGateway develop — Debian", "DStarGateway develop — Debian amd64")
            if (not release["prerelease"] or release["draft"] or
                    release["name"] not in old_titles or release["tag_name"] != "develop-debs"):
                raise RuntimeError("Refusing to migrate an unrelated release")
        else:
            release = github("POST", "releases", dict(metadata, draft=True))

    path = f"releases/{release['id']}"
    old = {a["name"]: a["id"] for a in release["assets"] if managed_asset(a["name"])}
    staged = {}
    renamed = {}
    suffix = "." + env["CIRCLE_BUILD_NUM"]
    moved = False
    try:
        # Stage the complete set before replacing the previous build.
        for name, content in files.items():
            asset = github("POST", path + "/assets?name=" + quote(name) + suffix, content)
            staged[name] = asset["id"]
            if asset["state"] != "uploaded" or asset["size"] != len(content):
                raise RuntimeError("Incomplete upload of " + name)
        if github("GET", "git/ref/heads/develop")["object"]["sha"] != sha:
            raise RuntimeError("develop moved during upload")
        for name, asset_id in old.items():
            if name not in files:
                continue
            github("PATCH", f"releases/assets/{asset_id}", {"name": name + ".old" + suffix})
            renamed[name] = asset_id
        for name, asset_id in staged.items():
            asset = github("PATCH", f"releases/assets/{asset_id}", {"name": name})
            if asset["name"] != name:
                raise RuntimeError(f"GitHub renamed {name!r} to {asset['name']!r}")
        if tag:
            github("PATCH", "git/refs/tags/" + TAG, {"sha": sha, "force": True})
            moved = True
        github("PATCH", path, dict(metadata, draft=False, make_latest="false"))
    except Exception:
        if release["draft"]:
            github("DELETE", path)
        else:
            for asset_id in staged.values():
                github("DELETE", f"releases/assets/{asset_id}")
            for name, asset_id in renamed.items():
                github("PATCH", f"releases/assets/{asset_id}", {"name": name})
            if moved:
                github("PATCH", "git/refs/tags/" + TAG, {"sha": tag["object"]["sha"], "force": True})
        raise
    for asset_id in old.values():
        github("DELETE", f"releases/assets/{asset_id}")


if __name__ == "__main__":
    publish()
