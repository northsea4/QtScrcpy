import os
import re
import subprocess
import sys

SEMVER_RE = re.compile(r"^v?(\d+\.\d+\.\d+)")


def parse_semver(raw):
    if not raw:
        return None
    m = SEMVER_RE.match(raw.strip())
    return m.group(1) if m else None


def run_git(args, cwd):
    try:
        res = subprocess.run(
            ["git"] + args,
            cwd=cwd,
            capture_output=True,
            text=True,
            timeout=15,
            check=False,
        )
        if res.returncode == 0:
            return res.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        pass
    return ""


def resolve_version(repo_root):
    # 1. Exact GitHub Actions tag ref when building a pushed tag
    ref_type = os.environ.get("GITHUB_REF_TYPE", "")
    ref_name = os.environ.get("GITHUB_REF_NAME", "")
    full_ref = os.environ.get("GITHUB_REF", "")
    if ref_type == "tag" and ref_name:
        ver = parse_semver(ref_name)
        if ver:
            return ver
    if full_ref.startswith("refs/tags/"):
        ver = parse_semver(full_ref[len("refs/tags/"):])
        if ver:
            return ver

    # 2. Nearest reachable tag from HEAD (accurate for local & branch builds)
    described = run_git(["describe", "--tags", "--abbrev=0"], repo_root)
    ver = parse_semver(described)
    if ver:
        return ver

    # 3. Fallback to highest semver tag in repo if HEAD has no ancestor tag
    tags_out = run_git(["tag", "--list", "--sort=-v:refname"], repo_root)
    for line in tags_out.splitlines():
        ver = parse_semver(line)
        if ver:
            return ver

    # 4. Safe fallback so CMake project(VERSION ...) never receives empty string
    return "0.0.0"


if __name__ == "__main__":
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    version = resolve_version(repo_root)
    version_file = os.path.join(repo_root, "QtScrcpy", "appversion")
    with open(version_file, "w", encoding="utf-8", newline="\n") as f:
        f.write(version + "\n")
    print(f"[generate-version] Resolved version: {version}")
    sys.exit(0)
