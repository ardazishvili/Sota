#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
  echo "Usage: $0 [--godot-version {4.4,4.5,4.6,4.7}]"
  echo 'Run as the non-root GitHub Actions runner user on Ubuntu x86-64 with sudo access.'
  echo 'Android SDK licenses are accepted interactively when the required NDK is missing.'
  exit
fi
godot_version=${SOTA_GODOT_VERSION:-4.7}
if [[ $# == 2 && $1 == --godot-version ]]; then
  godot_version=$2
  shift 2
fi
if [[ $# != 0 || $EUID == 0 || $(uname -m) != x86_64 ]]; then
  echo "Run $0 --help for requirements." >&2
  exit 1
fi
source /etc/os-release
if [[ $ID != ubuntu ]]; then
  echo 'This setup script requires Ubuntu.' >&2
  exit 1
fi

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
godot_checkout=$(python3 "$script_dir/scripts/godot_checkout.py" --version "$godot_version")
IFS=$'\t' read -r godot_source _ <<< "$godot_checkout"
sdk_root="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"
ndk_version=28.1.13356709
runner_dir="$HOME/actions-runner"
runner_version=2.338.2
staging=$(mktemp -d)
trap 'rm -rf -- "$staging"' EXIT

download() {
  curl --fail --silent --show-error --location --retry 3 "$1" --output "$staging/$2"
  printf '%s  %s\n' "$3" "$staging/$2" | sha256sum --check --status
}

sudo apt-get update
sudo apt-get install -y build-essential ca-certificates curl doctest-dev git \
  g++-mingw-w64-x86-64-posix openjdk-21-jre-headless pkg-config python3 python3-yaml scons \
  unzip util-linux wine wine64 xvfb xauth \
  libasound2-dev libdbus-1-dev libdecor-0-dev libfontconfig1-dev \
  libgl1-mesa-dev libpulse-dev libudev-dev libx11-dev libwayland-dev \
  libxcursor-dev libxi-dev libxinerama-dev libxkbcommon-dev libxrandr-dev libvulkan-dev
sudo update-alternatives --set x86_64-w64-mingw32-gcc /usr/bin/x86_64-w64-mingw32-gcc-posix
sudo update-alternatives --set x86_64-w64-mingw32-g++ /usr/bin/x86_64-w64-mingw32-g++-posix

mkdir -p "$(dirname -- "$godot_source")"
if [[ ! -e "$godot_source" && ! -L "$godot_source" ]]; then
  git clone --depth 1 --branch "$godot_version-stable" https://github.com/godotengine/godot.git "$godot_source"
fi
python3 "$script_dir/scripts/godot_checkout.py" --version "$godot_version" --validate >/dev/null

ndk_clang="$sdk_root/ndk/$ndk_version/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
if [[ ! -x "$ndk_clang" ]]; then
  tools_dir="$sdk_root/cmdline-tools/latest"
  sdkmanager="$tools_dir/bin/sdkmanager"
  if [[ ! -x "$sdkmanager" ]]; then
    download https://dl.google.com/android/repository/commandlinetools-linux-15859902_latest.zip \
      android-tools.zip 4e4c464f145a7512b57d088ac6c278c03c9eea610886b35a5e0804e74eedf583
    unzip -q "$staging/android-tools.zip" -d "$staging/android-tools"
    mkdir -p "$sdk_root/cmdline-tools"
    mv -T "$staging/android-tools/cmdline-tools" "$tools_dir"
  fi
  export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
  "$sdkmanager" --sdk_root="$sdk_root" --licenses
  "$sdkmanager" --sdk_root="$sdk_root" "ndk;$ndk_version"
  test -x "$ndk_clang"
fi

if [[ ! -x "$runner_dir/config.sh" || ! -x "$runner_dir/bin/Runner.Listener" ]]; then
  archive="actions-runner-linux-x64-$runner_version.tar.gz"
  download "https://github.com/actions/runner/releases/download/v$runner_version/$archive" \
    "$archive" baebf204307bac6193480852732f0aba2ae97b6c5597c244f4d5558390147c40
  mkdir -p "$staging/actions-runner"
  tar -xzf "$staging/$archive" -C "$staging/actions-runner"
  mv -T "$staging/actions-runner" "$runner_dir"
fi
sudo "$runner_dir/bin/installdependencies.sh"

echo "Runner prerequisites installed for $(id -un)."
echo "If this runner is new, register it from $runner_dir with the sota-linux label."
if [[ $sdk_root != "$HOME/Android/Sdk" ]]; then
  echo "Set ANDROID_HOME=$sdk_root in the runner service environment."
fi
