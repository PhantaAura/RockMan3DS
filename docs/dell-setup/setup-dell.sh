#!/bin/bash
# setup-dell.sh: set up Ubuntu 24.04 (on the Dell, or in WSL2 on Windows 11) for the
# 3DSPORTS projects (DELL-SETUP.md): build tools, devkitPro's 3DS toolchain, the
# GitHub CLI, and every private repo cloned into ~/3DSPORTS. Safe to run again: it
# skips what is already there and deletes nothing.
set -euo pipefail

ROOT="$HOME/3DSPORTS"

echo "== build tools (asks for your password)"
sudo apt-get update
sudo apt-get install -y build-essential git make cmake ninja-build pkg-config clang \
    python3 python3-venv python3-pip curl wget xz-utils tar gzip zip unzip \
    imagemagick ffmpeg patchelf gh

echo "== devkitPro: devkitARM, libctru and citro3d for the 3DS"
if [ ! -d /opt/devkitpro/devkitARM ]; then
    tmp="$(mktemp -d)"
    wget -O "$tmp/install-devkitpro-pacman" https://apt.devkitpro.org/install-devkitpro-pacman
    chmod +x "$tmp/install-devkitpro-pacman"
    sudo "$tmp/install-devkitpro-pacman"
    rm -rf "$tmp"
fi
sudo dkp-pacman -S --needed --noconfirm 3ds-dev
if ! grep -q DEVKITPRO "$HOME/.bashrc"; then
    cat >> "$HOME/.bashrc" <<'EOF'
export DEVKITPRO=/opt/devkitpro
export DEVKITARM=/opt/devkitpro/devkitARM
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"
EOF
fi
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"

echo "== GitHub sign-in (account PhantaAura; opens a browser code)"
if ! gh auth status >/dev/null 2>&1; then
    gh auth login --hostname github.com --git-protocol https --web
fi
gh auth setup-git

echo "== the repos, into $ROOT"
mkdir -p "$ROOT/TWW-Web" "$ROOT/psxrecomp-lab"
clone() { # clone REPO DIR [extra git clone args]
    local repo="$1" dir="$2"
    shift 2
    if [ -d "$ROOT/$dir/.git" ]; then
        echo "   $dir: already here"
    else
        git clone "$@" "https://github.com/$repo.git" "$ROOT/$dir"
    fi
}
clone PhantaAura/sonic-adventure-3ds-private sonic-adventure-3ds
clone PhantaAura/SA3DS-private SA3DS
clone PhantaAura/RockMan3DS-private RockMan3DS
clone PhantaAura/MMLUSRecomp-private psxrecomp-lab/MMLUSRecomp --recurse-submodules
clone PhantaAura/aurora-private TWW-Web/aurora
clone TwilitRealm/dusklight TWW-Web/dusklight
clone zeldaret/tww TWW-Web/tww
clone rickdgray/MegaManLegendsDecomp MegaManLegendsDecomp

# sonic-adventure-3ds keeps its upstreams as the Mac had them: falconnor's port as
# origin's partner, the public fork for the PR, and reshaped's decomp
s="$ROOT/sonic-adventure-3ds"
git -C "$s" remote get-url falconnor >/dev/null 2>&1 ||
    git -C "$s" remote add falconnor https://github.com/falconnor4/sonic-adventure-3ds.git
git -C "$s" remote get-url fork >/dev/null 2>&1 ||
    git -C "$s" remote add fork https://github.com/PhantaAura/sonic-adventure-3ds.git
git -C "$s" remote get-url upstream >/dev/null 2>&1 ||
    git -C "$s" remote add upstream https://github.com/reshaped/sonic-adventure.git

echo
echo "== done. Still by hand (DELL-SETUP.md):"
echo "   - Azahar: download it from https://github.com/azahar-emu/azahar/releases"
echo "   - copy the disc, saves and other files from iCloud as RESTORE.md says"
echo "   - for 3DS CIAs: makerom and bannertool (sonic-adventure-3ds/3DS.md)"
echo "   - open a new terminal so DEVKITPRO and PATH take effect"
