#!/usr/bin/env bash
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/bin"
sed "s|/etc/os-release|$tmp/os-release|g" \
    "$repo/tools/check-build-deps.sh" > "$tmp/check.sh"

cat > "$tmp/bin/uname" <<'EOF'
#!/usr/bin/env bash
printf 'Linux\n'
EOF
cat > "$tmp/bin/sudo" <<'EOF'
#!/usr/bin/env bash
[[ $1 == -A ]] || exit 99
printf 'sudo called\n' >> "$SUDO_LOG"
shift
exec "$@"
EOF
cat > "$tmp/bin/dpkg-query" <<'EOF'
#!/usr/bin/env bash
[[ ${QUERY_FAIL:-0} == 0 ]] || exit 1
printf '%s\n' "$DATABASE"
EOF
cp "$tmp/bin/dpkg-query" "$tmp/bin/rpm"
chmod +x "$tmp/bin/"*
export PATH="$tmp/bin:$PATH" SUDO_LOG="$tmp/sudo.log"

run_check() {
    local expected=$1 status=0
    shift
    output=$(bash "$tmp/check.sh" "$@" 2>&1) || status=$?
    if [[ $status != "$expected" ]]; then
        printf 'Expected status %s, got %s:\n%s\n' "$expected" "$status" "$output" >&2
        exit 1
    fi
}

cat > "$tmp/os-release" <<'EOF'
ID=ubuntu
ID_LIKE=debian
PRETTY_NAME="Test Ubuntu"
EOF
export DATABASE
DATABASE=$(printf 'installed %s\n' g++ make cmake qt6-base-dev qt6-serialport-dev \
    qt6-tools-dev qt6-l10n-tools libqt6sql6-sqlite libyaml-cpp-dev)
run_check 0
[[ $output == *'System: Test Ubuntu'* ]]
[[ $output == *'All listed required packages are installed.'* ]]
[[ $output == *'libhamlib-dev'* ]]
[[ $output != *'All required packages:'* ]]

run_check 0 --all
[[ $output == *'All required packages:'* && $output == *'cmake (installed)'* ]]
[[ $output == *'qt6-serialport-dev (installed)'* ]]

DATABASE=${DATABASE/installed qt6-serialport-dev/deinstall qt6-serialport-dev}
run_check 1
[[ $output == *'Missing required packages:'* && $output == *'qt6-serialport-dev'* ]]
run_check 1 --all
[[ $output == *'cmake (installed)'* && $output == *'qt6-serialport-dev (missing)'* ]]
if ((EUID != 0)); then
    [[ -s $SUDO_LOG ]]
fi

cat > "$tmp/os-release" <<'EOF'
ID=fedora
PRETTY_NAME="Test Fedora"
EOF
DATABASE=$(printf '%s\n' gcc-c++ make cmake qt6-qtbase-devel qt6-qtserialport-devel \
    qt6-qttools-devel qt6-linguist yaml-cpp-devel hamlib-devel)
run_check 0
[[ $output == *'System: Test Fedora'* && $output != *'Missing optional package'* ]]
DATABASE=${DATABASE/qt6-qtserialport-devel/}
run_check 1
[[ $output == *'qt6-qtserialport-devel'* ]]
run_check 1 --all
[[ $output == *'gcc-c++ (installed)'* && $output == *'qt6-qtserialport-devel (missing)'* ]]

export QUERY_FAIL=1
run_check 2
[[ $output == *'Cannot read the RPM package database.'* ]]
unset QUERY_FAIL
printf 'ID=unsupported\n' > "$tmp/os-release"
run_check 2
[[ $output == *'Unsupported distribution'* ]]
printf 'Dependency checker tests passed.\n'
