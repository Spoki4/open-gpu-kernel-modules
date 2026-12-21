#!/bin/bash
# Prepares a vast.ai VM (template: docker.io/vastai/kvm:ubuntu_cli_22.04, VMs
# only; a container cannot load our modules) for the tests, as root, with this
# tree rsynced to /root/open-gpu-kernel-modules. The image comes with Ubuntu
# 22.04 and NVIDIA's 580 driver loaded; nvt-session.sh needs KWin 6, which
# Ubuntu has from 25.04 on, so the machine is upgraded to 26.04 first (22.04 ->
# 24.04 -> 26.04, a reboot each). Run it again after each reboot until it says
# VAST READY; each run does the next step. Log: /root/vast-setup.log.
#
#   rsync -az --exclude 'local/*-logs/' --exclude 'local/game-logs/' --exclude _out/ ./ vast-gpu:/root/open-gpu-kernel-modules/
#   ssh vast-gpu 'bash /root/open-gpu-kernel-modules/local/cloud/vast-setup.sh'   # until VAST READY
#
# Then the tests run as root: local/vm/fulltest.sh --here (see README, "A rented GPU machine").
set -uo pipefail
exec > >(tee -a /root/vast-setup.log) 2>&1
export DEBIAN_FRONTEND=noninteractive
TREE=/root/open-gpu-kernel-modules
REL=$(. /etc/os-release; echo "$VERSION_ID")
say() { echo "VAST $*"; }

# 1. No NVIDIA driver of the image: unloaded, purged, nouveau kept away (the .run refuses it).
if dpkg -l | grep -qE '^ii +(nvidia-|libnvidia-)'; then
    systemctl disable --now nvidia-persistenced 2>/dev/null
    for m in nvidia_drm nvidia_modeset nvidia_uvm nvidia_peermem nvidia; do rmmod $m 2>/dev/null; done
    apt-get purge -y -q 'nvidia-*' 'libnvidia-*' 'xserver-xorg-video-nvidia-*' || { say FAIL purge; exit 1; }
    apt-get autoremove -y -q
fi
printf 'blacklist nouveau\noptions nouveau modeset=0\n' >/etc/modprobe.d/blacklist-nouveau.conf

# 2. Up to 26.04, one release a run (each ends with a reboot).
if [[ $REL != 26.04 ]]; then
    apt-get update -q && apt-get dist-upgrade -y -q -o Dpkg::Options::=--force-confold || { say FAIL dist-upgrade; exit 1; }
    apt-get install -y -q update-manager-core
    sed -i 's/^Prompt=.*/Prompt=lts/' /etc/update-manager/release-upgrades
    say "upgrading from $REL, the machine reboots; run this again afterwards"
    do-release-upgrade -f DistUpgradeViewNonInteractive || { say FAIL release-upgrade from $REL; exit 1; }
    update-initramfs -u
    systemctl reboot
    exit 0
fi

# 3. Build deps, our modules, NVIDIA's userspace of the same release (cloud/setup.sh, as root).
if ! grep -q 'SETUP DONE' /root/setup.log 2>/dev/null || [[ ! -e $TREE/kernel-open/nvidia.ko ]]; then
    bash "$TREE/local/cloud/setup.sh"
    grep -q 'SETUP DONE' /root/setup.log || { tail -20 /root/setup.log; say FAIL setup; exit 1; }
fi
ver=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$TREE/version.mk")
if ! [[ -e /usr/bin/nvidia-smi ]]; then
    sh /root/NVIDIA-Linux-x86_64-$ver.run --silent --no-kernel-modules --no-questions --ui=none ||
        { tail -30 /var/log/nvidia-installer.log; say FAIL userspace; exit 1; }
fi

# 4. Our modules, loaded by hand (not at boot: a module that hangs the GPU must not come back by itself).
d=/lib/modules/$(uname -r)/updates/nvidia-local
mkdir -p "$d" && cp "$TREE"/kernel-open/*.ko "$d"/ && depmod -a
printf 'blacklist nvidia\nblacklist nvidia_drm\nblacklist nvidia_modeset\nblacklist nvidia_uvm\n' >/etc/modprobe.d/nvidia-local-noauto.conf
if ! [[ -e /proc/driver/nvidia/vidmem_hints ]]; then
    for m in nvidia_drm nvidia_modeset nvidia_uvm nvidia; do rmmod $m 2>/dev/null; done
    for m in nvidia nvidia_modeset nvidia_drm nvidia_uvm; do modprobe $m || { say FAIL modprobe $m; exit 1; }; done
fi
[[ -e /proc/driver/nvidia/vidmem_hints ]] || { say FAIL "the loaded modules are not this tree's"; exit 1; }

# 5. The headless desktop for nvtest (KWin 6, Chrome) and the test tools.
command -v kwin_wayland >/dev/null && command -v google-chrome >/dev/null || {
    bash "$TREE/local/cloud/setup-desktop.sh"; grep -q 'SETUPD DONE' /root/setup-desktop.log || { say FAIL desktop; exit 1; }; }
grep -q 'SETUPD FAIL' /root/setup-desktop.log && { grep 'SETUPD FAIL' /root/setup-desktop.log; say FAIL desktop; exit 1; }
"$TREE/local/build.sh" tools >/root/build-tools.log 2>&1 || { tail -5 /root/build-tools.log; say FAIL tools; exit 1; }

nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv,noheader
kwin_wayland --version
say READY
