# Shared source pins and build commands for makepkg and CPack.
linux_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
linux_version=$(<"$linux_dir/../../version.txt")
linux_version=${linux_version%$'\r'}
linux_release=15
if [[ ! "$linux_version" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
    echo "Invalid Wanxiang version in version.txt: $linux_version" >&2
    return 1
fi

_fcitx=6ba1fa41f281b89f8b2e5596816af5bba6171c3c
_evo=b6b093455f1b9ec7201e4427735e98745e128afc
_lua=a7d42f48b23ba86ae741e7bfec2bdbc834f95d48
_luajit=14d8a7a27dc8c626ab9e7c7e9e50b6df6def4f03
_octagram=92ecea510ddf80db8aa12ccf667edaef7e10ffe3
_scheme=bfe6d4b49d245a740473bb1132d9fa73f538cdb1

linux_sources=(
    "fcitx5-rime-$_fcitx.tar.gz::https://codeload.github.com/fcitx/fcitx5-rime/tar.gz/$_fcitx"
    "librime-evo-$_evo.tar.gz::https://codeload.github.com/amzxyz/librime-evo/tar.gz/$_evo"
    "librime-evo-lua-$_lua.tar.gz::https://codeload.github.com/amzxyz/librime-evo-lua/tar.gz/$_lua"
    "luajit-$_luajit.tar.gz::https://codeload.github.com/LuaJIT/LuaJIT/tar.gz/$_luajit"
    "librime-evo-octagram-$_octagram.tar.gz::https://codeload.github.com/amzxyz/librime-evo-octagram/tar.gz/$_octagram"
    "rime-wanxiang-$_scheme.tar.gz::https://codeload.github.com/amzxyz/rime-wanxiang/tar.gz/$_scheme"
)
linux_source_sha256=(
    'd0cf72271c25d680af334ea128a2d68cd190fb5a0658c71aa6f204be18d6f870'
    '62fec43c441269195e0e7678a76cbc1a8b12b1a44749ac19388aeb3f52ba3dd3'
    'c4343c31da2888855925d2ee184eeeb7a9a12ef6b1f086d4cf1daf22f49aed78'
    'daf57ed14e863e70ca202909a4ec4c2fda8e271e6c9dd00c502242ebc4ccbe79'
    '1ed254e566064ca98124aac1c128c6a0ba12da0ff78b9f52b360ac6709dabca6'
    '93722f21f0770eb4b1004cdc7512dca451ee5eb4d23304489358eaf9ec010a02'
)

prepare_linux_sources() {
    local sources=$1
    local adapter="$sources/fcitx5-rime-$_fcitx"
    local evo="$sources/librime-evo-$_evo"
    local lua="$evo/plugins/lua"

    patch --directory="$adapter" -p1 --batch --forward < "$linux_dir/fcitx5-wanxiang.patch"
    mkdir -p "$lua/thirdparty/luajit" "$evo/plugins/octagram"
    cp -a "$sources/librime-evo-lua-$_lua/." "$lua/"
    cp -a "$sources/LuaJIT-$_luajit/." "$lua/thirdparty/luajit/"
    cp -a "$sources/librime-evo-octagram-$_octagram/." "$evo/plugins/octagram/"
}

build_linux() {
    local project=$1 sources=$2 build_dir=$3
    cmake -S "$project" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
        -DWANXIANG_VERSION="$linux_version" \
        -DWANXIANG_PACKAGE_RELEASE="$linux_release" \
        -DWANXIANG_FCITX_RIME_SOURCE="$sources/fcitx5-rime-$_fcitx" \
        -DWANXIANG_EVO_SOURCE="$sources/librime-evo-$_evo" \
        -DWANXIANG_SCHEME_SOURCE="$sources/rime-wanxiang-$_scheme" \
        -DWANXIANG_REPOSITORY="$linux_dir/../.." \
        -DWANXIANG_DESKTOP_TOOL="$linux_dir/../../shared/tools/desktop_scheme.py" \
        -DWANXIANG_ICON="$linux_dir/../../shared/brand/wanxiang.svg"
    cmake --build "$build_dir" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-1}"
}
