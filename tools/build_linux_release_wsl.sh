#!/usr/bin/env bash
set -euo pipefail

windows_root=${1:?Pass the Windows checkout path as a WSL path}
if [[ ! -d "$windows_root" ]]; then
  echo "Windows checkout path does not exist: $windows_root" >&2
  exit 1
fi

if [[ ! -r /etc/os-release ]]; then
  echo "Cannot identify the WSL distribution." >&2
  exit 1
fi
. /etc/os-release
if [[ "${ID:-}" != ubuntu || "${VERSION_ID:-}" != "22.04" ]]; then
  echo "Linux release packaging requires Ubuntu 22.04 in WSL." >&2
  exit 1
fi
if [[ "$(id -u)" == 0 ]]; then
  echo "Run this build as the Ubuntu user's normal account, not root." >&2
  exit 1
fi

jobs=${VENTURE_BASELINE_JOBS:-4}
export VENTURE_BASELINE_JOBS=$jobs

sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  ca-certificates curl dbus-daemon flatpak fuse-overlayfs librsvg2-common rsync \
  ostree podman slirp4netns uidmap

podman info >/dev/null
dbus-run-session -- flatpak remote-add --user --if-not-exists flathub \
  https://dl.flathub.org/repo/flathub.flatpakrepo
dbus-run-session -- flatpak install --user -y --noninteractive flathub \
  org.gnome.Platform//51

root="$HOME/.cache/lazervr-release-worktree"
mkdir -p "$root"
rsync -a --delete \
  --exclude='/.deps/' --exclude='/build/' --exclude='/dist/' \
  "$windows_root/" "$root/"
cd "$root"

tools/linux-baseline/baseline.sh image
tools/linux-baseline/baseline.sh run python3 tools/bootstrap.py --jdk --ccache
tools/linux-baseline/baseline.sh deps
tools/linux-baseline/baseline.sh release

appimagetool="$root/.deps/appimagetool"
appimagetool_url=https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
appimagetool_sha256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
if ! printf '%s  %s\n' "$appimagetool_sha256" "$appimagetool" | sha256sum -c --status 2>/dev/null; then
  mkdir -p "$root/.deps"
  temporary="$appimagetool.tmp.$$"
  trap 'rm -f -- "$temporary"' EXIT
  curl -fsSL -o "$temporary" "$appimagetool_url"
  printf '%s  %s\n' "$appimagetool_sha256" "$temporary" | sha256sum -c -
  chmod +x "$temporary"
  mv -f -- "$temporary" "$appimagetool"
  trap - EXIT
fi

export APPIMAGE_EXTRACT_AND_RUN=1
dbus-run-session -- env APPIMAGETOOL="$appimagetool" \
  bash tools/packaging/linux/build_packages.sh --out dist/packages

windows_dist="$windows_root/dist"
export_staging="$windows_dist/.packages-wsl-$$"
export_target="$windows_dist/packages-wsl"
backup=""
mkdir -p "$windows_dist" "$export_staging"
trap 'if [[ -d "$export_staging" ]]; then rm -rf -- "$export_staging"; fi' EXIT
cp -a dist/packages/. "$export_staging/"
if [[ -e "$export_target" ]]; then
  backup="$windows_dist/packages-wsl.previous-$(date +%Y%m%d-%H%M%S)-$$"
  mv -- "$export_target" "$backup"
fi
if ! mv -- "$export_staging" "$export_target"; then
  if [[ -n "$backup" ]]; then
    mv -- "$backup" "$export_target"
  fi
  exit 1
fi
trap - EXIT
echo "Linux release packages exported to: $export_target"
