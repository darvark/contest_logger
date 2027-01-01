#!/usr/bin/env bash
set -euo pipefail
umask 022

usage() {
    cat <<'EOF'
Usage: bash tools/package-appimage.sh [options]

Build a Linux AppImage for Contest Logger.
  --linuxdeploy PATH       Default: ./linuxdeploy-x86_64.AppImage
    --qt-plugin PATH         Optional Qt deployment plugin; otherwise deploy Qt plugins directly
  --no-hamlib              Build without hardware CAT/CW support
  --no-rtty-audio          Build without native RTTY audio
  --no-rtty-codec2         Build without the optional codec2 decoder
    --skip-tests             Accepted for compatibility (tests are always disabled)
  --build-dir PATH         Default: build-appimage
  --output-dir PATH        Default: packages/appimage
  --jobs N                 Parallel build jobs (default: 2)
  --overwrite              Replace the same-version AppImage if it exists
  -h, --help               Show this help

Build dependencies (CMake, C++20, Qt 6 development files, yaml-cpp, and
Hamlib, PortAudio, codec2 and libsamplerate) must already be installed
unless explicitly disabled. AppImage tooling does not install dependencies.
EOF
}

die() {
    printf 'Error: %s\n' "$*" >&2
    exit 1
}

require_command() {
    command -v "$1" >/dev/null 2>&1 || die "Missing required command: $1"
}

source_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
linuxdeploy=${LINUXDEPLOY:-"$source_dir/linuxdeploy-x86_64.AppImage"}
qt_plugin=${LINUXDEPLOY_QT_PLUGIN:-}
build_dir="$PWD/build-appimage"
output_dir="$PWD/packages/appimage"
jobs=2
hamlib=ON
rtty_audio=ON
rtty_codec2=ON
overwrite=0

while (($#)); do
    case "$1" in
        --linuxdeploy|--qt-plugin|--build-dir|--output-dir|--jobs)
            (($# >= 2)) && [[ -n $2 && $2 != --* ]] || die "Missing value for $1"
            case "$1" in
                --linuxdeploy) linuxdeploy=$2 ;;
                --qt-plugin) qt_plugin=$2 ;;
                --build-dir) build_dir=$2 ;;
                --output-dir) output_dir=$2 ;;
                --jobs) jobs=$2 ;;
            esac
            shift 2
            ;;
        --no-hamlib) hamlib=OFF; shift ;;
        --no-rtty-audio) rtty_audio=OFF; shift ;;
        --no-rtty-codec2) rtty_codec2=OFF; shift ;;
        --skip-tests) shift ;;
        --overwrite) overwrite=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown option: $1 (see --help)" ;;
    esac
done

[[ $jobs =~ ^[1-9][0-9]*$ ]] || die "--jobs must be a positive integer"
[[ $(uname -s) == Linux ]] || die "Run this script on Linux."
[[ $(uname -m) == x86_64 ]] || die "The configured linuxdeploy tool supports x86_64 only."

for tool in cmake c++; do
    require_command "$tool"
done
if [[ ! -x $linuxdeploy ]]; then
    linuxdeploy=$(command -v linuxdeploy || true)
fi
[[ -n $linuxdeploy && -x $linuxdeploy ]] ||
    die "linuxdeploy not found. Use --linuxdeploy PATH or set LINUXDEPLOY."
linuxdeploy=$(cd -- "$(dirname -- "$linuxdeploy")" && pwd)/$(basename -- "$linuxdeploy")

if [[ -z $qt_plugin ]]; then
    for candidate in \
        "$(dirname -- "$linuxdeploy")/linuxdeploy-plugin-qt-x86_64.AppImage" \
        "$(dirname -- "$linuxdeploy")/linuxdeploy-plugin-qt"; do
        if [[ -x $candidate ]]; then
            qt_plugin=$candidate
            break
        fi
    done
fi
if [[ -z $qt_plugin ]]; then
    qt_plugin=$(command -v linuxdeploy-plugin-qt || true)
fi
if [[ -n $qt_plugin ]]; then
    [[ -x $qt_plugin ]] || die "Qt deployment plugin is not executable: $qt_plugin"
    qt_plugin=$(cd -- "$(dirname -- "$qt_plugin")" && pwd)/$(basename -- "$qt_plugin")
fi

qmake=$(command -v qmake6 || command -v qmake || true)
[[ -n $qmake ]] || die "Qt qmake was not found; install the Qt 6 development tools."
qt_version=$("$qmake" -query QT_VERSION 2>/dev/null || true)
[[ $qt_version == 6.* ]] || die "Expected Qt 6 qmake, found '${qt_version:-unknown}'."

mkdir -p -- "$build_dir" "$output_dir"
build_dir=$(cd -- "$build_dir" && pwd)
output_dir=$(cd -- "$output_dir" && pwd)

cmake -S "$source_dir" -B "$build_dir" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DBUILD_SHARED_LIBS=OFF \
    -DBUILD_TESTING=OFF \
    -DCONTEST_LOGGER_BUILD_DOC_TOOLS=OFF \
    -DLOGGER_ENABLE_HAMLIB="$hamlib" \
    -DLOGGER_REQUIRE_HAMLIB="$hamlib" \
    -DLOGGER_ENABLE_RTTY_AUDIO="$rtty_audio" \
    -DLOGGER_REQUIRE_RTTY_AUDIO="$rtty_audio" \
    -DLOGGER_ENABLE_RTTY_CODEC2="$rtty_codec2" \
    -DLOGGER_REQUIRE_RTTY_CODEC2="$rtty_codec2"
cmake --build "$build_dir" --config Release --parallel "$jobs"

version=$(sed -n 's/^set(CPACK_PACKAGE_VERSION "\(.*\)")$/\1/p' \
    "$build_dir/CPackConfig.cmake")
[[ -n $version ]] || die "Could not determine package version from CPackConfig.cmake."
output_file="$output_dir/ContestLogger-$version-x86_64.AppImage"
if [[ -e $output_file && $overwrite == 0 ]]; then
    die "Output already exists: $output_file (use --overwrite to replace it)."
fi

work_dir=$(mktemp -d "$build_dir/appimage-work.XXXXXXXX")
trap 'rm -rf -- "$work_dir"' EXIT
appdir="$work_dir/ContestLogger.AppDir"
plugin_bin="$work_dir/plugin-bin"
mkdir -p -- "$appdir" "$plugin_bin"
if [[ -n $qt_plugin ]]; then
    ln -s -- "$qt_plugin" "$plugin_bin/linuxdeploy-plugin-qt"
fi
DESTDIR="$appdir" cmake --install "$build_dir" --config Release

desktop_file="$appdir/usr/share/applications/contest-logger.desktop"
[[ -x $appdir/usr/bin/contest_logger ]] || die "Installed contest_logger binary is missing."
[[ -x $appdir/usr/bin/contest_logger_server ]] || die "Installed server binary is missing."
[[ -f $desktop_file ]] || die "Installed desktop entry is missing."

printf 'Building AppImage: %s\n' "$output_file"
if ((overwrite)); then
    rm -f -- "$output_file"
fi
deploy_args=(
    --appdir "$appdir"
    --executable "$appdir/usr/bin/contest_logger"
    --executable "$appdir/usr/bin/contest_logger_server"
    --desktop-file "$desktop_file"
    --icon-file "$source_dir/resources/contest-logger.png"
)
if [[ -n $qt_plugin ]]; then
    deploy_args+=(--plugin qt)
else
    qt_plugins=$("$qmake" -query QT_INSTALL_PLUGINS)
    [[ -d $qt_plugins ]] || die "Qt plugin directory not found: $qt_plugins"
    mkdir -p -- "$appdir/usr/plugins"
    cp -a -- "$qt_plugins/." "$appdir/usr/plugins/"
    printf '[Paths]\nPrefix=..\nPlugins=plugins\n' > "$appdir/usr/bin/qt.conf"
    printf '[Paths]\nPrefix=usr\nPlugins=plugins\n' > "$appdir/qt.conf"
    deploy_args+=(--deploy-deps-only "$appdir/usr/plugins")
    printf 'Qt plugin was not found; copied Qt plugins from %s.\n' "$qt_plugins"
fi
(
    cd -- "$output_dir"
    APPIMAGE_EXTRACT_AND_RUN=1 \
    OUTPUT="$output_file" \
    QMAKE="$qmake" \
    PATH="$plugin_bin:$PATH" \
        "$linuxdeploy" "${deploy_args[@]}" --output appimage
)
[[ -s $output_file && -x $output_file ]] ||
    die "linuxdeploy did not create an executable AppImage at $output_file."
printf 'Created: %s\n' "$output_file"