#!/usr/bin/env bash
set -euo pipefail
# Match the VPK toolchain without consuming anonymous Docker Hub pulls.
export VITASDK="$RUNNER_TEMP/vitasdk"
export VITASDK_CHANNEL=2026.08
export VITASDK_BOOTSTRAP_SHA256=313c21bea55f4f4350a67a00699dd97d68454bda3f33d4bc09531167831dd63d
cd "$RUNNER_TEMP"
curl --fail --location --retry 3 -o bootstrap-vitasdk.sh https://github.com/vitasdk/vdpm/releases/download/v0.1.6/bootstrap-vitasdk.sh
echo 'd578abb9954962500faae652327c65778da93aecc57179ef62ccc202f495cbc7  bootstrap-vitasdk.sh' | sha256sum -c -
bash bootstrap-vitasdk.sh --install-dir "$VITASDK"
echo "VITASDK=$VITASDK" >> "$GITHUB_ENV"
echo "$VITASDK/bin" >> "$GITHUB_PATH"
