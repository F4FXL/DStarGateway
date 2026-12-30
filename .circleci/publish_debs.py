# Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later
"""Publish the two Debian packages from the current CircleCI workspace."""

import json
import os
from pathlib import Path
import subprocess
from urllib.error import HTTPError
from urllib.request import Request, urlopen

REPO = "F4FXL/DStarGateway"
TAG = "develop-debs"
TITLE = "DStarGateway develop — Debian amd64"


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


def packages(root=Path("/tmp/packages")):
    files = {}
    versions = set()
    for suite in ("trixie", "forky"):
        package, = (root / suite).glob("dstargateway_*_amd64.deb")
        for field, expected in (("Package", "dstargateway"), ("Architecture", "amd64")):
            if subprocess.check_output(["dpkg-deb", "-f", package, field], text=True).strip() != expected:
                raise ValueError(f"Unexpected {field} in {package}")
        versions.add(subprocess.check_output(["dpkg-deb", "-f", package, "Version"], text=True).strip())
        files[f"dstargateway_{suite}_amd64.deb"] = package.read_bytes()
    if len(versions) != 1:
        raise ValueError("Debian package versions differ")
    return files


def publish():
    env = os.environ
    if (env["CIRCLE_BRANCH"] != "develop" or
            env["CIRCLE_PROJECT_USERNAME"] + "/" + env["CIRCLE_PROJECT_REPONAME"] != REPO):
        return
    sha = env["CIRCLE_SHA1"]
    files = packages()
    if github("GET", "git/ref/heads/develop")["object"]["sha"] != sha:
        print("Skipping superseded develop build", sha)
        return

    metadata = dict(tag_name=TAG, target_commitish=sha, name=TITLE, prerelease=True,
                    body=f"Unsigned development packages built from {sha}.")
    release = lookup("releases/tags/" + TAG)
    tag = lookup("git/ref/tags/" + TAG)
    if bool(release) != bool(tag) or (tag and tag["object"]["type"] != "commit"):
        raise RuntimeError("Check the existing develop-debs tag and release")
    if not release:
        release = github("POST", "releases", dict(metadata, draft=True))
    if not release["prerelease"] or release["name"] != TITLE or release["tag_name"] != TAG:
        raise RuntimeError("Refusing to replace an unrelated release")

    path = f"releases/{release['id']}"
    old = {a["name"]: a["id"] for a in release["assets"] if a["name"] in files}
    staged = {}
    renamed = {}
    suffix = "." + env["CIRCLE_BUILD_NUM"]
    moved = False
    try:
        # Upload both files before disturbing either permanent download link.
        for name, content in files.items():
            asset = github("POST", path + "/assets?name=" + name + suffix, content)
            staged[name] = asset["id"]
            if asset["state"] != "uploaded" or asset["size"] != len(content):
                raise RuntimeError("Incomplete upload of " + name)
        if github("GET", "git/ref/heads/develop")["object"]["sha"] != sha:
            raise RuntimeError("develop moved during upload")
        for name, asset_id in old.items():
            github("PATCH", f"releases/assets/{asset_id}", {"name": name + ".old" + suffix})
            renamed[name] = asset_id
        for name, asset_id in staged.items():
            github("PATCH", f"releases/assets/{asset_id}", {"name": name})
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
