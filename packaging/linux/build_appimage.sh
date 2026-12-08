#!/usr/bin/env bash
# Build the MDBridge AppImage from a release build.
#
#   packaging/linux/build_appimage.sh [--build DIR] [--out DIR] [--work DIR]
#
# Steps: cmake --install into an AppDir -> linuxdeploy and its Qt plugin bundle Qt (xcb and offscreen
# platform plugins) and the libraries that not every Linux system has -> fallback copies of the
# desktop libraries Qt needs, each for hosts without it -> check of what the host must provide ->
# licences -> appimagetool. Result: OUT/MDBridge-<version>-x86_64.AppImage (default OUT: dist/).
#
# --build: the configured and built CMake tree (default: build/release; docs/BUILDING.md). Build on
# the oldest distribution the AppImage must run on (glibc is the host's): Rocky Linux 9 for
# releases. Needs curl (to fetch the pinned tools), file, and rpm or dpkg for the licences.
#
# Environment:
#   QMAKE                qmake of the Qt the build used (default: found from the build's CMake cache)
#   LINUXDEPLOY, LINUXDEPLOY_PLUGIN_QT, APPIMAGETOOL
#                        local copies of the tools instead of the pinned downloads below
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BUILD="$ROOT/build/release"
OUT="$ROOT/dist"
WORK="$ROOT/build/appimage"

# pinned tool releases (sha256 of the release files)
LINUXDEPLOY_URL="https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_SHA256="c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d"
PLUGIN_QT_URL="https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage"
PLUGIN_QT_SHA256="15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724"
APPIMAGETOOL_URL="https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage"
APPIMAGETOOL_SHA256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"

while [ $# -gt 0 ]; do
    case "$1" in
        --build) BUILD="$(realpath -m "$2")"; shift 2 ;;
        --out) OUT="$(realpath -m "$2")"; shift 2 ;;
        --work) WORK="$(realpath -m "$2")"; shift 2 ;;
        -h|--help) sed -n '2,19p' "$0"; exit 0 ;;
        *) echo "unknown option: $1" >&2; exit 2 ;;
    esac
done

[ -f "$BUILD/CMakeCache.txt" ] || { echo "no CMake build in $BUILD (see docs/BUILDING.md)" >&2; exit 1; }
cache() { sed -n "s/^$1:[A-Z]*=//p" "$BUILD/CMakeCache.txt" | head -n 1; }
VERSION="$(cache CMAKE_PROJECT_VERSION)"
ARCH="$(uname -m)"
QT_DIR="$(cd "$(cache Qt6_DIR)/../../.." && pwd)"  # <Qt>/lib/cmake/Qt6 -> <Qt>
export QMAKE="${QMAKE:-$QT_DIR/bin/qmake}"
[ -x "$QMAKE" ] || { echo "qmake not found ($QMAKE); set QMAKE" >&2; exit 1; }
echo "== MDBridge $VERSION ($ARCH), Qt $("$QMAKE" -query QT_VERSION) at $QT_DIR"
mkdir -p "$WORK/tools" "$OUT"

# fetch(<url> <sha256> <file>): download a pinned tool once and check it
fetch() {
    local target="$WORK/tools/$3"
    if [ ! -x "$target" ]; then
        curl -fsSL --retry 3 -o "$target.part" "$1"
        echo "$2  $target.part" | sha256sum -c --quiet - || { echo "checksum mismatch: $1" >&2; exit 1; }
        chmod +x "$target.part" && mv "$target.part" "$target"
    fi
    echo "$target"
}
LINUXDEPLOY="${LINUXDEPLOY:-$(fetch "$LINUXDEPLOY_URL" "$LINUXDEPLOY_SHA256" linuxdeploy-x86_64.AppImage)}"
PLUGIN_QT="${LINUXDEPLOY_PLUGIN_QT:-$(fetch "$PLUGIN_QT_URL" "$PLUGIN_QT_SHA256" linuxdeploy-plugin-qt-x86_64.AppImage)}"
APPIMAGETOOL="${APPIMAGETOOL:-$(fetch "$APPIMAGETOOL_URL" "$APPIMAGETOOL_SHA256" appimagetool-x86_64.AppImage)}"
# linuxdeploy finds its plugins on PATH; containers and CI runners have no FUSE
mkdir -p "$WORK/plugins" && ln -sf "$PLUGIN_QT" "$WORK/plugins/linuxdeploy-plugin-qt"
export PATH="$WORK/plugins:$PATH" APPIMAGE_EXTRACT_AND_RUN=1

echo "== install into the AppDir"
APPDIR="$WORK/AppDir"
rm -rf "$APPDIR"
cmake --install "$BUILD" --prefix "$APPDIR/usr" > "$WORK/install.log"
# video encoding: FFmpeg's and SVT-AV1's shared libraries (packaging/ffmpeg) come with the install
if [ "$(cache MDBRIDGE_FFMPEG)" = ON ] && ! ls "$APPDIR"/usr/lib/libavcodec.so.* > /dev/null 2>&1; then
    echo "the build uses FFmpeg (MDBRIDGE_FFMPEG=ON) but its libraries were not installed" >&2
    exit 1
fi

# RNAdo, the workflow planner (milestone 7 W3-A) and since milestone 9 wave R the main window that the
# AppImage opens: its desktop entry and icons in the AppDir (the install put them there); AppRun starts
# it under its own name for `AppImage rnado ...` and links named rnado*
for f in usr/share/applications/rnado.desktop usr/share/icons/hicolor/256x256/apps/rnado.png \
         usr/share/icons/hicolor/scalable/apps/rnado.svg; do
    [ -e "$APPDIR/$f" ] || { echo "the install did not put $f into the AppDir" >&2; exit 1; }
done

# fontconfig's configuration for hosts without one (AppRun); the figure fonts are compiled in
install -D -m 644 "$HERE/fonts.conf" "$APPDIR/usr/share/mdbridge/fontconfig/fonts.conf"

echo "== linuxdeploy (Qt and libraries)"
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so"  # headless checks; xcb is always deployed
# the build's Qt, not a distribution's Qt that may be installed too; the libraries the install put
# into usr/lib (FFmpeg's) resolve there
LD_LIBRARY_PATH="$QT_DIR/lib:$APPDIR/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$LINUXDEPLOY" --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/mdbridge" \
    --desktop-file "$APPDIR/usr/share/applications/mdbridge.desktop" \
    --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/mdbridge.png" \
    --custom-apprun "$HERE/AppRun" \
    --plugin qt > "$WORK/linuxdeploy.log" 2>&1 || { tail -n 40 "$WORK/linuxdeploy.log"; exit 1; }
# JPEG figures (charts / preview as .jpg) need Qt's JPEG image plugin: linuxdeploy-plugin-qt deploys the
# image formats with Qt Gui; checked (and added if a plugin version leaves it out)
if [ ! -e "$APPDIR/usr/plugins/imageformats/libqjpeg.so" ]; then
    install -D -m 755 "$QT_DIR/plugins/imageformats/libqjpeg.so" "$APPDIR/usr/plugins/imageformats/libqjpeg.so"
    echo "   added imageformats/libqjpeg.so"
fi
# PubChem look-ups (HTTPS) need Qt's OpenSSL TLS backend (it loads the host's OpenSSL when used);
# linuxdeploy-plugin-qt deploys it with Qt Network; checked like the JPEG plugin
if [ ! -e "$APPDIR/usr/plugins/tls/libqopensslbackend.so" ]; then
    install -D -m 755 "$QT_DIR/plugins/tls/libqopensslbackend.so" "$APPDIR/usr/plugins/tls/libqopensslbackend.so"
    echo "   added tls/libqopensslbackend.so"
fi
# the Vulkan loader is the graphics driver's: never bundle one
if ls "$APPDIR"/usr/lib/libvulkan.so* > /dev/null 2>&1; then
    echo "the AppDir contains a Vulkan loader; it must come from the host" >&2
    exit 1
fi

echo "== fallback libraries (each used only on hosts without it)"
# Qt needs these desktop libraries as soon as it loads, also for the command line. Desktops have
# them (and their copies must match the graphics driver), but minimal and server installs (a cluster
# node used over ssh -X, CI runners) may lack them. Each copy (these and what they need) goes into a
# folder of its own, usr/lib/fallback/<name>/<name>: AppRun puts on the library path only the
# folders of the libraries the host lacks (the GL dispatch libraries, glvnd, as one unit), so the
# host's copies of the others still win.
FALLBACK_LIBS="libGL.so.1 libEGL.so.1 libX11.so.6 libX11-xcb.so.1 libxcb.so.1 libfontconfig.so.1 libfreetype.so.6"
# what even minimal systems have; never bundled. glibc's own parts (libresolv: Qt Network's DNS
# look-ups) must match the host's glibc; libcom_err (Kerberos, which Qt Network's GSSAPI
# authentication brings) is in every base system (bare Rocky Linux 9 and Ubuntu images), as
# linuxdeploy's exclude list assumes.
HOST_CORE='^(ld-linux-x86-64\.so\.2|lib(c|m|dl|pthread|rt|resolv)\.so\.[0-9]+|libstdc\+\+\.so\.6|libgcc_s\.so\.1|libz\.so\.1|libgpg-error\.so\.0|libcom_err\.so\.2)$'
FALLBACK="$APPDIR/usr/lib/fallback"
mkdir -p "$FALLBACK"
for key in $FALLBACK_LIBS; do
    path="$(ldconfig -p | awk -v n="$key" '$1 == n && /x86-64/ {print $NF; exit}')"
    [ -n "$path" ] || { echo "$key is not installed on the build machine" >&2; exit 1; }
    { echo "$key $path"; ldd "$path" | awk '$2 == "=>" && $3 ~ /^\// {print $1, $3}'; } |
        while read -r name file; do
            if [[ ! "$name" =~ $HOST_CORE ]] && [ ! -e "$APPDIR/usr/lib/$name" ] && [ ! -e "$FALLBACK/$name" ]; then
                mkdir -p "$FALLBACK/$name"
                cp -L "$file" "$FALLBACK/$name/$name"
            fi
        done
done
# the GL dispatch libraries (glvnd) are one unit for AppRun: a member linuxdeploy put into usr/lib
# goes with the others
for lib in "$APPDIR"/usr/lib/lib{GLdispatch,GLX,GL,EGL,OpenGL,GLESv1_CM,GLESv2}.so.*; do
    [ -e "$lib" ] || continue
    name="$(basename "$lib")"
    mkdir -p "$FALLBACK/$name" && mv "$lib" "$FALLBACK/$name/$name"
done
echo "   $(cd "$FALLBACK" && echo *)"

echo "== libraries taken from the host"
# everything else must be in the AppImage (e.g. libOpenGL.so.0 is missing on many systems)
host_libs="$(find "$APPDIR/usr" -type f \( -name '*.so*' -o -perm -u+x \) -exec sh -c \
    'readelf -d "$1" 2>/dev/null | sed -n "s/.*(NEEDED).*\[\(.*\)\]/\1/p"' _ {} \; | sort -u |
    while read -r lib; do [ -e "$APPDIR/usr/lib/$lib" ] || [ -e "$FALLBACK/$lib/$lib" ] || echo "$lib"; done)"
echo "   $(echo $host_libs)"
unexpected="$(echo "$host_libs" | grep -vE "$HOST_CORE" || true)"
if [ -n "$unexpected" ]; then
    echo "the AppImage would need these libraries from the host: $(echo $unexpected)" >&2
    exit 1
fi

echo "== licences of the bundled system libraries"
LICENSES="$APPDIR/usr/share/doc/mdbridge/licenses/system"
mkdir -p "$LICENSES"
for lib in "$APPDIR"/usr/lib/*.so* "$FALLBACK"/*/*.so*; do
    name="$(basename "$lib")"
    [ -e "$QT_DIR/lib/$name" ] && continue  # Qt's own (and its ICU): Qt's notice covers them
    [[ "$name" =~ ^lib(avcodec|avformat|avutil|swscale|SvtAv1Enc)\.so ]] && continue  # licenses/FFmpeg-*, SVT-AV1-*
    source="$(ldconfig -p | awk -v n="$name" '$1 == n {print $NF; exit}')"
    [ -n "$source" ] || source="$(find /usr/lib64 /usr/lib /lib64 /lib -name "$name" 2>/dev/null | head -n 1)"
    package=""
    if command -v rpm > /dev/null && [ -n "$source" ]; then
        package="$(rpm -qf --qf '%{NAME}\n' "$source" 2>/dev/null | head -n 1)" || package=""
        for f in $(rpm -qL "$package" 2>/dev/null; rpm -qd "$package" 2>/dev/null | grep -iE 'copying|license' || true); do
            [ -f "$f" ] && mkdir -p "$LICENSES/$package" && cp "$f" "$LICENSES/$package/"
        done
    elif command -v dpkg > /dev/null && [ -n "$source" ]; then
        package="$(dpkg -S "$(readlink -f "$source")" 2>/dev/null | head -n 1 | cut -d: -f1)" || package=""
        [ -f "/usr/share/doc/$package/copyright" ] && mkdir -p "$LICENSES/$package" &&
            cp "/usr/share/doc/$package/copyright" "$LICENSES/$package/"
    fi
    printf '   %-32s %s\n' "$name" "${package:-(package not found)}"
done

echo "== appimagetool"
target="$OUT/MDBridge-$VERSION-$ARCH.AppImage"
rm -f "$target"
ARCH="$ARCH" "$APPIMAGETOOL" --no-appstream "$APPDIR" "$target" > "$WORK/appimagetool.log" 2>&1 ||
    { tail -n 40 "$WORK/appimagetool.log"; exit 1; }
chmod +x "$target"

echo "== done"
du -sh "$APPDIR" | sed 's/^/   AppDir:   /'
du -sh "$target" | sed 's/^/   AppImage: /'
