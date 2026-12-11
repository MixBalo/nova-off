#!/usr/bin/env bash
# Build the self-contained Linux release script.
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
DIST="$ROOT/dist"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/nova-off-build.XXXXXX")"
trap 'rm -rf "$STAGE"' EXIT

mkdir -p "$DIST"
cp -a "$ROOT/theme" "$STAGE/theme"
cp "$ROOT/autoconfig/autoconfig.js" "$STAGE/autoconfig.js"
cp "$ROOT/autoconfig/mozilla.cfg" "$STAGE/mozilla.cfg"

OUT="$DIST/nova-off-linux.sh"
cp "$ROOT/linux/installer.sh" "$OUT"
printf '\n%s\n' "__NOVA_OFF_PAYLOAD_BELOW__" >> "$OUT"
tar -czf - -C "$STAGE" . | base64 -w0 >> "$OUT"
printf '\n' >> "$OUT"
chmod 755 "$OUT"

echo "Built: $OUT"
echo "Size:  $(du -h "$OUT" | cut -f1)"
