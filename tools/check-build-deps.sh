#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: bash tools/check-build-deps.sh [--all]

List missing system packages for building Contest Logger on Debian/Ubuntu
or Fedora. Hamlib is reported separately because it is optional.
  --all  Also list all required packages and their installed status.
The package database is read with sudo; no packages are installed or updated.
Exit status: 0 = required packages installed, 1 = missing, 2 = error.
EOF
}

die() {
    printf 'Error: %s\n' "$*" >&2
    exit 2
}

show_all=0
while (($#)); do
    case "$1" in
        --all) show_all=1; shift ;;
        -h|--help) (($# == 1)) || die "Unexpected arguments."; usage; exit 0 ;;
        *) die "Unknown option: $1 (see --help)." ;;
    esac
done

[[ $(uname -s) == Linux ]] || die "This script requires Linux."
[[ -r /etc/os-release ]] || die "Cannot read /etc/os-release."
. /etc/os-release
printf 'System: %s\n' "${PRETTY_NAME:-${ID:-unknown}}"

case " ${ID:-} ${ID_LIKE:-} " in
    *" debian "*|*" ubuntu "*)
        manager=dpkg-query
        required=(g++ make cmake qt6-base-dev qt6-serialport-dev
            qt6-tools-dev qt6-l10n-tools libqt6sql6-sqlite libyaml-cpp-dev)
        optional=(libhamlib-dev)
        ;;
    *" fedora "*)
        manager=rpm
        required=(gcc-c++ make cmake qt6-qtbase-devel qt6-qtserialport-devel
            qt6-qttools-devel qt6-linguist yaml-cpp-devel)
        optional=(hamlib-devel)
        ;;
    *) die "Unsupported distribution: ${ID:-unknown}. Supported: Debian, Ubuntu and Fedora." ;;
esac

command -v "$manager" >/dev/null 2>&1 || die "Missing package database tool: $manager."
root=()
if ((EUID != 0)); then
    command -v sudo >/dev/null 2>&1 || die "sudo is required to read the package database."
    root=(sudo -A)
    printf 'Reading the package database using sudo; authentication may be required.\n'
fi

if [[ $manager == dpkg-query ]]; then
    if ! installed=$("${root[@]}" dpkg-query -W -f='${db:Status-Status} ${binary:Package}\n'); then
        die "Cannot read the dpkg package database."
    fi
else
    if ! installed=$("${root[@]}" rpm -qa --qf '%{NAME}\n'); then
        die "Cannot read the RPM package database."
    fi
fi

declare -A present=()
while IFS= read -r line; do
    if [[ $manager == dpkg-query ]]; then
        [[ $line == "installed "* ]] || continue
        line=${line#installed }
        line=${line%%:*}
    fi
    [[ -z $line ]] || present["$line"]=1
done <<< "$installed"

missing=()
if ((show_all)); then
    printf '\nAll required packages:\n'
fi
for package in "${required[@]}"; do
    if [[ ${present[$package]+yes} ]]; then
        ((show_all == 0)) || printf '  %s (installed)\n' "$package"
    else
        missing+=("$package")
        ((show_all == 0)) || printf '  %s (missing)\n' "$package"
    fi
done
if ((${#missing[@]})); then
    printf '\nMissing required packages:\n'
    printf '  %s\n' "${missing[@]}"
else
    printf '\nAll listed required packages are installed.\n'
fi

for package in "${optional[@]}"; do
    if [[ ! ${present[$package]+yes} ]]; then
        printf '\nMissing optional package (Hamlib CAT/CW support):\n  %s\n' "$package"
    fi
done
printf '\nPackage presence only is checked; versions, custom installations and build configuration are not verified.\n'
((${#missing[@]} == 0)) || exit 1
