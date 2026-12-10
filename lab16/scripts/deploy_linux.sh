#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build="${1:-build/release}"
dest="${2:-dist/linux}"
[[ -n "$dest" && "$dest" != "." && "$dest" != "/" ]]
if [[ -e "$dest" && ! -f "$dest/.deploydemo-distribution" ]]; then
  printf '%s\n' "Refusing to overwrite an unrelated path: $dest" >&2
  exit 1
fi
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel 3
case "$dest" in /*) ;; *) dest="$PWD/$dest";; esac
mkdir -p "$(dirname "$dest")"
stage="$(mktemp -d "$(dirname "$dest")/deploydemo.XXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
cmake --install "$build" --prefix "$stage"
mkdir -p "$stage/lib" "$stage/plugins"
qtpaths="${QTPATHS:-$(command -v qtpaths6 || command -v qtpaths || true)}"
[[ -n "$qtpaths" ]] || { echo "Qt 6 qtpaths not found; set QTPATHS" >&2; exit 1; }
plugins="$("$qtpaths" --query QT_INSTALL_PLUGINS)"
libs="$("$qtpaths" --query QT_INSTALL_LIBS)"
[[ -d "$plugins" && -d "$libs" ]] || exit 1
for plugin in platforms/libqxcb.so platforms/libqoffscreen.so sqldrivers/libqsqlite.so imageformats/libqsvg.so iconengines/libqsvgicon.so tls/libqopensslbackend.so; do
    [[ -f "$plugins/$plugin" ]] || { echo "Required plugin absent: $plugin" >&2; exit 1; }
    install -D -m 755 "$plugins/$plugin" "$stage/plugins/$plugin"
done
find "$stage/plugins" -type f -print0 | while IFS= read -r -d '' p; do
    printf '%s\n' "$p"
done > "$stage/targets"
printf '%s\n' "$stage/bin/DeployDemo" >> "$stage/targets"
while IFS= read -r p; do
    deps="$(LD_LIBRARY_PATH="$libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ldd "$p")"
    if grep -q 'not found' <<< "$deps"; then printf '%s\n' "$deps" >&2; exit 1; fi
    while read -r name path; do
        [[ -n "$name" && -e "$path" ]] || continue
        case "$name" in libQt6*.so.6|libicu*.so.*|libssl.so.*|libcrypto.so.*) cp -L -- "$path" "$stage/lib/$name";; esac
    done < <(awk '/=> \/.*\(/ {print $1,$3}' <<<"$deps")
done < "$stage/targets"
openssl="$(ldconfig -p | awk '/libssl\.so\.3 .*=>/ { if(!seen++) print $NF }')"
if [[ -f "$openssl" ]];then
    cp -L -- "$openssl" "$stage/lib/libssl.so.3"
    crypt="$(ldconfig -p | awk '/libcrypto\.so\.3 .*=>/ { if(!seen++) print $NF }')"
    [[ -f "$crypt" ]] && cp -L -- "$crypt" "$stage/lib/libcrypto.so.3"
fi
rm "$stage/targets"
printf '[Paths]\nPrefix=..\nPlugins=plugins\nLibraries=lib\n' > "$stage/bin/qt.conf"
cat > "$stage/DeployDemo" <<'LAUNCH'
#!/usr/bin/env bash
set -euo pipefail
base="$(cd "$(dirname "$0")" && pwd)"
export LD_LIBRARY_PATH="$base/lib"
export QT_PLUGIN_PATH="$base/plugins"
exec "$base/bin/DeployDemo" "$@"
LAUNCH
chmod +x "$stage/DeployDemo"
: > "$stage/.deploydemo-distribution"
env -u QT_QPA_PLATFORM_PLUGIN_PATH -u QT_PLUGIN_PATH -u LD_LIBRARY_PATH QT_QPA_PLATFORM=offscreen "$stage/DeployDemo" --self-test
if [[ -e "$dest" ]]; then rm -rf -- "$dest"; fi
mv -- "$stage" "$dest"
trap - EXIT
printf 'Запуск: %s/DeployDemo\n' "$dest"
