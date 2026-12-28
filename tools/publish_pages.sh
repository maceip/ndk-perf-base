#!/usr/bin/env bash
# Enable and publish the static illustrated page for ndk-perf-base via
# GitHub Pages (workflow build mode). The site has no build step: the files in
# site/ are what gets served.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SITE_DIR="${ROOT_DIR}/site"

if ! command -v gh >/dev/null 2>&1; then
  echo "Error: GitHub CLI (gh) is required to configure and trigger GitHub Pages." >&2
  exit 1
fi

echo "==> Checking the static site..."
for file in index.html crown.css crown.js engine.js instrument.js digits.bin; do
  if [ ! -f "${SITE_DIR}/${file}" ]; then
    echo "Error: ${SITE_DIR}/${file} is missing." >&2
    exit 1
  fi
done

REPO="$(gh repo view --json nameWithOwner --jq .nameWithOwner)"
echo "==> Ensuring GitHub Pages (workflow mode) is enabled for ${REPO}..."
if gh api "repos/${REPO}/pages" >/dev/null 2>&1; then
  gh api --method PUT "repos/${REPO}/pages" -f build_type=workflow >/dev/null
else
  gh api --method POST "repos/${REPO}/pages" -f build_type=workflow >/dev/null
fi

echo "==> Triggering GitHub Pages workflow (pages.yml) on main..."
gh workflow run pages.yml --ref main

PAGES_URL="$(gh api "repos/${REPO}/pages" --jq .html_url)"
echo "==> GitHub Pages deployment triggered."
echo "    Site URL: ${PAGES_URL}"
echo "    Track status: gh run list --workflow=pages.yml --limit 3"
