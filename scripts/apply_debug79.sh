#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
PATCH="${REPO_ROOT}/patches/debug79-skip-pcie-reset.patch"

if git -C "${REPO_ROOT}" apply --reverse --check "${PATCH}" >/dev/null 2>&1; then
    echo "DEBUG79 patch is already applied."
    exit 0
fi

git -C "${REPO_ROOT}" apply --check "${PATCH}"
git -C "${REPO_ROOT}" apply "${PATCH}"

echo "DEBUG79 patch applied to aicwf_pcie.c."
echo "Review with: git -C ${REPO_ROOT} diff -- aic8800_linux_drvier/drivers/aicwf_pcie.c"
