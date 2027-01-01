#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/bin"
sed "s|/etc/os-release|$tmp/os-release|g" \
    "$repo/tools/package-linux.sh" > "$tmp/package.sh"

ln -s /bin/bash "$tmp/bin/bash"
ln -s "$(command -v uname)" "$tmp/bin/uname"
for tool in cmake cpack c++ dpkg-deb dpkg-shlibdeps; do
    ln -s /bin/true "$tmp/bin/$tool"
done
cat > "$tmp/bin/sudo" <<'EOF'
#!/bin/bash
[[ ${1:-} != -A ]] || shift
exec "$@"
EOF
cat > "$tmp/bin/apt-get" <<'EOF'
#!/bin/bash
if [[ $1 == install ]]; then
    printf '%s\n' "$@" > "$PACKAGE_LOG"
    exit 42
fi
EOF
cp "$tmp/bin/apt-get" "$tmp/bin/dnf"
chmod +x "$tmp/bin/sudo" "$tmp/bin/apt-get" "$tmp/bin/dnf"
export PACKAGE_LOG="$tmp/packages.log"

printf 'ID=debian\n' > "$tmp/os-release"
status=0
output=$(PATH="$tmp/bin" /bin/bash "$tmp/package.sh" --format deb 2>&1) || status=$?
[[ $status == 1 && $output == *'Missing tool: file.'* ]]

status=0
PATH="$tmp/bin" /bin/bash "$tmp/package.sh" --install-deps >/dev/null 2>&1 || status=$?
[[ $status == 42 ]]
for package in file qt6-serialport-dev qt6-tools-dev qt6-l10n-tools \
    portaudio19-dev libcodec2-dev libsamplerate0-dev; do
    grep -Fxq "$package" "$PACKAGE_LOG"
done

printf 'ID=fedora\n' > "$tmp/os-release"
status=0
PATH="$tmp/bin" /bin/bash "$tmp/package.sh" --install-deps >/dev/null 2>&1 || status=$?
[[ $status == 42 ]]
for package in qt6-qtserialport-devel qt6-qttools-devel qt6-linguist \
    portaudio-devel codec2-devel libsamplerate-devel; do
    grep -Fxq "$package" "$PACKAGE_LOG"
done
status=0
PATH="$tmp/bin" /bin/bash "$tmp/package.sh" --install-deps \
    --no-rtty-audio --no-rtty-codec2 >/dev/null 2>&1 || status=$?
[[ $status == 42 ]]
for package in portaudio-devel codec2-devel libsamplerate-devel; do
    ! grep -Fxq "$package" "$PACKAGE_LOG"
done
printf 'Package dependency tests passed.\n'
