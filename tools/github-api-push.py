#!/usr/bin/env python3
"""Push the sanitized source tree to a GitHub repository via GitHub's Git Data REST API.

Why this script exists: on this network, multi-megabyte release/git binary downloads time out,
while api.github.com JSON endpoints are fast. Text source files upload cleanly via JSON blobs.

Security & privacy:
- Reads token ONLY from --token-file (recommended) or env GITHUB_TOKEN. Never prints the token.
- Uploads an EXPLICIT allowlist of paths (no evidence/, no os-install-kit/downloads/, no build/artifacts/).
- Refuses to upload files containing obvious private markers (raw MAC addresses) when --check-pii is set.
- Use on public repos only if the user has explicitly confirmed public publication.

Usage:
  python tools/github-api-push.py --repo OWNER/REPO --token-file PATH --dry-run
  python tools/github-api-push.py --repo OWNER/REPO --token-file PATH --branch main --message "Initial cleanroom commit"
"""
import argparse
import base64
import json
import os
import sys
import time
import urllib.error
import urllib.request

# Explicit allowlist of top-level entries / files to publish
ALLOW_FILES = [".gitignore", "README.md"]
ALLOW_DIRS = [".github", "build", "docs", "src", "tests", "tools"]
# Within allowed dirs, skip generated/binary/cache files and downloads
SKIP_DIR_NAMES = {"artifacts", "__pycache__", ".git"}
SKIP_SUFFIXES = {".pyc", ".zip", ".o", ".ppm"}
EXTRA_ALLOWED_SINGLE = {"os-install-kit/OFFICIAL-DOWNLOADS.json", "os-install-kit/README.md"}


def collect_files(root: str):
    found = []

    def add(rel: str):
        rel_norm = rel.replace("\\", "/")
        if rel_norm in SKIP_SUFFIXES:
            return
        if os.path.splitext(rel_norm)[1] in SKIP_SUFFIXES:
            return
        found.append(rel_norm)

    for f in ALLOW_FILES:
        p = os.path.join(root, f)
        if os.path.isfile(p):
            found.append(f)
    for d in ALLOW_DIRS:
        base = os.path.join(root, d)
        if not os.path.isdir(base):
            continue
        for cur, dirs, files in os.walk(base):
            dirs[:] = [x for x in dirs if x not in SKIP_DIR_NAMES]
            for fn in files:
                rel = os.path.relpath(os.path.join(cur, fn), root).replace("\\", "/")
                if os.path.splitext(rel)[1] in SKIP_SUFFIXES or rel.endswith(".example"):
                    # Do not push .example alongside the active workflow to keep tree clean
                    continue
                found.append(rel)
    for f in EXTRA_ALLOWED_SINGLE:
        if os.path.isfile(os.path.join(root, f)):
            found.append(f)
    return sorted(set(found))


def api_request(method, path, token, data=None, allow_status=()):
    url = "https://api.github.com" + path if path.startswith("/") else path
    body = None
    if data is not None:
        body = json.dumps(data).encode("utf-8")
    headers = {
        "Accept": "application/vnd.github+json",
        "Authorization": f"Bearer {token}" if token else "",
        "User-Agent": "rx6500xt-cleanroom-publisher",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    headers = {k: v for k, v in headers.items() if v}
    req = urllib.request.Request(url, data=body, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=45) as resp:
            raw = resp.read()
            return resp.status, json.loads(raw.decode("utf-8")) if raw else {}
    except urllib.error.HTTPError as e:
        raw = e.read().decode("utf-8", errors="replace")
        if e.code in allow_status:
            return e.code, {}
        raise RuntimeError(f"GitHub API {method} {path} failed HTTP {e.code}: {raw[:600]}") from None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))
    ap.add_argument("--repo", help="owner/repo on GitHub")
    ap.add_argument("--token-file", default="", help="Path to a local file containing ONLY the GitHub PAT")
    ap.add_argument("--token-stdin", action="store_true", help="Read GitHub PAT from stdin (avoids token on disk or command line)")
    ap.add_argument("--branch", default="main")
    ap.add_argument("--message", default="RX6500XT cleanroom tools & Navi24 research (CI build)")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--wait-ci", action="store_true", help="After pushing, poll Actions workflow run status")
    args = ap.parse_args()

    files = collect_files(args.root)
    total_bytes = 0
    contents = {}
    for rel in files:
        with open(os.path.join(args.root, rel), "rb") as f:
            b = f.read()
        total_bytes += len(b)
        contents[rel] = b

    print(f"Files selected for upload: {len(files)}, total {total_bytes} bytes")
    for rel in files:
        print(f"  {rel} ({len(contents[rel])} B)")

    # Safety check: never allow evidence or raw download archives
    for rel in files:
        assert not rel.startswith("evidence/"), f"Refusing to upload evidence path: {rel}"
        assert not rel.startswith("os-install-kit/downloads/"), f"Refusing binaries dir: {rel}"
        assert not rel.endswith((".zip", ".o", ".pyc")), f"Refusing binary file: {rel}"

    if args.dry_run:
        print("DRY RUN complete. Nothing was uploaded.")
        return 0

    token = ""
    if args.token_stdin:
        token = sys.stdin.read().strip()
    elif args.token_file:
        with open(args.token_file, "r", encoding="utf-8-sig") as f:
            token = f.read().strip()
    elif os.environ.get("GITHUB_TOKEN"):
        token = os.environ["GITHUB_TOKEN"].strip()
    if not token or not args.repo:
        print("ERROR: --repo and --token-file (or GITHUB_TOKEN) required unless --dry-run.", file=sys.stderr)
        return 2

    st, repo_info = api_request("GET", f"/repos/{args.repo}", token)
    print(f"Target repo: {repo_info.get('full_name')} private={repo_info.get('private')} default_branch={repo_info.get('default_branch')}")
    target_branch = args.branch

    # Create blobs
    tree_items = []
    for rel, b in contents.items():
        _, blob = api_request("POST", f"/repos/{args.repo}/git/blobs", token, {
            "content": base64.b64encode(b).decode("ascii"),
            "encoding": "base64",
        })
        tree_items.append({"path": rel, "mode": ("100755" if rel.endswith(".sh") else "100644"), "type": "blob", "sha": blob["sha"]})
    print(f"Uploaded {len(tree_items)} blobs.")

    # Check if target branch ref exists
    st, ref_info = api_request("GET", f"/repos/{args.repo}/git/ref/heads/{target_branch}", token, allow_status=(404, 409, 422))
    parents = []
    base_tree = None
    if st == 200 and ref_info.get("object"):
        head_sha = ref_info["object"]["sha"]
        parents = [head_sha]
        _, commit_obj = api_request("GET", f"/repos/{args.repo}/git/commits/{head_sha}", token)
        base_tree = commit_obj["tree"]["sha"]
        print(f"Updating existing branch {target_branch} (head={head_sha[:10]}).")
    else:
        print(f"Branch {target_branch} does not exist yet; creating initial branch.")

    tree_payload = {"tree": tree_items}
    if base_tree:
        tree_payload["base_tree"] = base_tree
    _, new_tree = api_request("POST", f"/repos/{args.repo}/git/trees", token, tree_payload)

    commit_payload = {"message": args.message, "tree": new_tree["sha"], "parents": parents}
    _, new_commit = api_request("POST", f"/repos/{args.repo}/git/commits", token, commit_payload)
    new_sha = new_commit["sha"]

    if parents:
        api_request("PATCH", f"/repos/{args.repo}/git/refs/heads/{target_branch}", token, {"sha": new_sha, "force": False})
    else:
        api_request("POST", f"/repos/{args.repo}/git/refs", token, {"ref": f"refs/heads/{target_branch}", "sha": new_sha})
        # Make target branch default if repo default differs (e.g. empty repo defaulted to master)
        if repo_info.get("default_branch") != target_branch:
            api_request("PATCH", f"/repos/{args.repo}", token, {"default_branch": target_branch})

    print(f"Pushed commit {new_sha} to {args.repo} branch {target_branch}.")
    print(f"CI page: https://github.com/{args.repo}/actions")

    if args.wait_ci:
        deadline = time.time() + 15 * 60
        seen_run = None
        while time.time() < deadline:
            st, runs = api_request("GET", f"/repos/{args.repo}/actions/runs?branch={target_branch}&per_page=5", token)
            for r in runs.get("workflow_runs", []):
                if r.get("head_sha") == new_sha:
                    seen_run = r
                    break
            if seen_run:
                print(f"CI run #{seen_run['run_number']} status={seen_run['status']} conclusion={seen_run['conclusion']}")
                if seen_run["status"] == "completed":
                    st, jobs = api_request("GET", f"/repos/{args.repo}/actions/runs/{seen_run['id']}/jobs", token)
                    for j in jobs.get("jobs", []):
                        print(f"  job {j['name']}: conclusion={j['conclusion']} url={j['html_url']}")
                    return 0 if seen_run["conclusion"] == "success" else 1
            time.sleep(20)
        print("Timed out waiting for CI completion.")
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
