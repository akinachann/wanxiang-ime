#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 || ( "$1" != DEB && "$1" != RPM ) ]]; then
    echo "Usage: bash $0 {DEB|RPM} OUTPUT_DIR" >&2
    exit 2
fi

recipe=$(cd -- "$(dirname -- "$0")" && pwd)
source "$recipe/build-common.sh"
mkdir -p -- "$2"
output=$(cd -- "$2" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/sources"

for i in "${!linux_sources[@]}"; do
    source=${linux_sources[i]}
    archive=${source%%::*}
    url=${source#*::}
    archive_dir=$work
    if [[ -n "${WANXIANG_SOURCE_CACHE:-}" && -f "$WANXIANG_SOURCE_CACHE/$archive" ]]; then
        archive_dir=$WANXIANG_SOURCE_CACHE
    else
        curl --fail --location --retry 3 --output "$work/$archive" "$url"
    fi
    (
        cd -- "$archive_dir"
        printf '%s  %s\n' "${linux_source_sha256[i]}" "$archive" | sha256sum --check
    )
    tar -xzf "$archive_dir/$archive" -C "$work/sources"
done

prepare_linux_sources "$work/sources"
build_linux "$recipe" "$work/sources" "$work/build"
cpack --config "$work/build/CPackConfig.cmake" -G "$1" -B "$work/packages"
case "$1" in
    DEB) install -m644 "$work/packages/"*.deb "$output/" ;;
    RPM) install -m644 "$work/packages/"*.rpm "$output/" ;;
esac
