#!/bin/zsh
# Local macOS development loop for obs-autoreframe that does not need Xcode.
#
# Compiles the plugin with the Command Line Tools against the OBS 31.1.1
# headers (the same version CI builds against), links it to the libobs of the
# installed OBS.app, and installs it as a user plugin.
#
#   tools/macos-dev.sh build      # build into build_dev/obs-autoreframe.plugin
#   tools/macos-dev.sh install    # build + copy into ~/Library/Application Support/obs-studio/plugins
#   tools/macos-dev.sh uninstall  # remove the installed plugin
#
# Official/release builds still use the CMake presets (Xcode) or GitHub Actions.

set -euo pipefail

ROOT=${0:A:h:h}
DEPS=$ROOT/.deps-dev
OUT=$ROOT/build_dev
OBS_APP=${OBS_APP:-/Applications/OBS.app}
PLUGINS_DIR="$HOME/Library/Application Support/obs-studio/plugins"
NAME=obs-autoreframe

OBS_VERSION=31.1.1
OBS_SHA256=39751f067bacc13d44b116c5138491b5f1391f91516d3d590d874edd21292291
ORT_VERSION=1.23.2
ORT_SHA256=49ae8e3a66ccb18d98ad3fe7f5906b6d7887df8a5edd40f49eb2b14e20885809

fetch() { # url sha256 dest
  if [[ ! -f $3 ]]; then
    print "Downloading ${1:t}..."
    curl -fsSL -o "$3.part" "$1"
    if [[ $(shasum -a 256 "$3.part" | cut -d' ' -f1) != "$2" ]]; then
      print -u2 "Checksum mismatch for $1"; rm -f "$3.part"; exit 1
    fi
    mv "$3.part" "$3"
  fi
}

deps() {
  mkdir -p $DEPS
  local obs_dir=$DEPS/obs-studio-$OBS_VERSION
  if [[ ! -d $obs_dir/libobs ]]; then
    fetch "https://github.com/obsproject/obs-studio/archive/refs/tags/$OBS_VERSION.tar.gz" $OBS_SHA256 $DEPS/obs.tar.gz
    tar -xzf $DEPS/obs.tar.gz -C $DEPS obs-studio-$OBS_VERSION/libobs obs-studio-$OBS_VERSION/frontend/api
    printf '#pragma once\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n' > $obs_dir/libobs/obsconfig.h
  fi
  local ort_dir=$DEPS/onnxruntime-osx-universal2-$ORT_VERSION
  if [[ ! -d $ort_dir ]]; then
    fetch "https://github.com/microsoft/onnxruntime/releases/download/v$ORT_VERSION/onnxruntime-osx-universal2-$ORT_VERSION.tgz" \
      $ORT_SHA256 $DEPS/ort.tgz
    tar -xzf $DEPS/ort.tgz -C $DEPS
  fi
  OBS_INC=$obs_dir/libobs
  OBS_FRONTEND_INC=$obs_dir/frontend/api
  ORT_DIR=$ort_dir
}

build() {
  [[ -d $OBS_APP ]] || { print -u2 "OBS not found at $OBS_APP (set OBS_APP)"; exit 1; }
  deps
  local version=$(python3 -c "import json;print(json.load(open('$ROOT/buildspec.json'))['version'])")
  local arch=$(uname -m)
  local bundle=$OUT/$NAME.plugin/Contents
  rm -rf $OUT
  mkdir -p $OUT/obj $bundle/MacOS $bundle/Frameworks $bundle/Resources

  sed -e "s/@CMAKE_PROJECT_NAME@/$NAME/" -e "s/@CMAKE_PROJECT_VERSION@/$version-dev/" \
    $ROOT/src/plugin-support.c.in > $OUT/plugin-support.c

  local -a common=(-O2 -g -arch $arch -mmacosx-version-min=13.4 -fvisibility=hidden
    -I$OBS_INC -I$OBS_FRONTEND_INC -I$ROOT/src -isystem $ORT_DIR/include)
  local -a warn=(-Wall -Wextra -Werror -Wno-missing-field-initializers -Wno-unused-function
    -Wshorten-64-to-32 -Wno-error=shorten-64-to-32 -Wcomma -Wsign-compare -Wvla)

  print "Compiling ($arch)..."
  for f in $ROOT/src/plugin-main.c $OUT/plugin-support.c; do
    clang -std=c17 $common $warn -c $f -o $OUT/obj/${f:t}.o
  done
  for f in $ROOT/src/*.cpp $ROOT/src/core/*.cpp; do
    clang++ -std=c++17 $common $warn -c $f -o $OUT/obj/${f:t}.o
  done

  clang++ -bundle -arch $arch -mmacosx-version-min=13.4 $OUT/obj/*.o \
    -F $OBS_APP/Contents/Frameworks -framework libobs \
    $OBS_APP/Contents/Frameworks/obs-frontend-api.dylib \
    $ORT_DIR/lib/libonnxruntime.$ORT_VERSION.dylib -Wl,-rpath,@loader_path/../Frameworks \
    -o $bundle/MacOS/$NAME 2> >(grep -v "built for newer version" >&2)

  cp $ORT_DIR/lib/libonnxruntime.$ORT_VERSION.dylib $bundle/Frameworks/
  cp -R $ROOT/data/ $bundle/Resources/
  cat > $bundle/Info.plist <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$NAME</string>
<key>CFBundleIdentifier</key><string>io.github.j-l-a.obs-autoreframe</string>
<key>CFBundleName</key><string>$NAME</string>
<key>CFBundlePackageType</key><string>BNDL</string>
<key>CFBundleShortVersionString</key><string>$version</string>
</dict></plist>
PLIST
  codesign --force --sign - $bundle/Frameworks/libonnxruntime.$ORT_VERSION.dylib >/dev/null 2>&1
  codesign --force --sign - $OUT/$NAME.plugin >/dev/null 2>&1
  print "Built $OUT/$NAME.plugin"
}

install_plugin() {
  if pgrep -xq OBS; then
    print -u2 "OBS is running: quit it first so the new build is loaded."; exit 1
  fi
  build
  mkdir -p $PLUGINS_DIR
  rm -rf "$PLUGINS_DIR/$NAME.plugin"
  cp -R $OUT/$NAME.plugin "$PLUGINS_DIR/"
  print "Installed to $PLUGINS_DIR/$NAME.plugin"
}

case ${1:-install} in
  build) build ;;
  install) install_plugin ;;
  uninstall) rm -rf "$PLUGINS_DIR/$NAME.plugin" && print "Removed $PLUGINS_DIR/$NAME.plugin" ;;
  *) print -u2 "usage: $0 [build|install|uninstall]"; exit 2 ;;
esac
