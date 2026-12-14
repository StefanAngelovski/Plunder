#!/usr/bin/env bash
# Builds build/flatpak/Plunder.flatpak (a single-file bundle) from the repo. Run from its root in
# the flatpak builder image, which needs --privileged for flatpak-builder's sandbox. Not at /app:
# the image keeps its own tools there.
#   docker run --rm --privileged -v "$PWD":/src -w /src \
#       ghcr.io/flathub-infra/flatpak-github-actions:freedesktop-24.08 packaging/linux/build-flatpak.sh
# Install it with: flatpak install --user Plunder.flatpak
set -euo pipefail
cd "$(dirname "$0")/../.."
app_id=io.github.stefanangelovski.Plunder
out=build/flatpak
mkdir -p "$out"
# The image ships flatpak; flatpak-builder comes as the org.flatpak.Builder app.
if command -v flatpak-builder >/dev/null; then
    builder=(flatpak-builder)
else
    flatpak install -y --noninteractive --system flathub org.flatpak.Builder >/dev/null
    builder=(flatpak run --filesystem="$PWD" org.flatpak.Builder)
fi
"${builder[@]}" --disable-rofiles-fuse --force-clean --state-dir="$out/state" --repo="$out/repo" \
    "$out/app" "packaging/linux/$app_id.yml"
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$out/repo" "$out/Plunder.flatpak" "$app_id"
echo "$out/Plunder.flatpak"
