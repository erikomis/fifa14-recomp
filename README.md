# FIFA 14 — static recompilation for Android

🌐 **English** · [Português (BR)](README.pt-BR.md)

A native port of **FIFA 14** (Xbox 360, title ID `454109C3`, media ID
`21C7EF7C`) to **Android arm64**, built with static recompilation on
[ReXGlue](https://github.com/rexglue/rexglue-sdk): the game's PowerPC code is
translated to C++ and compiled into native libraries, with graphics on Vulkan.
It is not an emulator.

It builds on the *2014 FIFA World Cup Brazil* recompilation by
[HossEz](https://github.com/HossEz/fifa-world-cup-2014-recompiled) and its
Android port by
[viverdonck-star](https://github.com/viverdonck-star/fifaworldcup14android),
which share much of the same EA engine. See [CREDITS.md](CREDITS.md).

> [!WARNING]
> **Early alpha.** It runs on one Android tablet. Long sessions and most game
> modes have not been validated, and frame rate drops near the goal are still
> being investigated.

> **This repository contains no game data and nothing translated from it.**
> Everyone generates that locally from their own legitimate copy. A fan
> project, not affiliated with Electronic Arts, EA Sports, FIFA or Microsoft.

## Status

| | |
| --- | --- |
| Android arm64 (Vulkan) | 🧪 boots and plays on one tablet |
| Game folder (extracted, with `default.xex`) or `.iso` selection | 🧪 |
| On-screen touch controls | 🧪 |
| Frame rate near the goal | ⏳ drops, under investigation |
| Other devices, other disc editions | ❓ not tested |
| macOS | ⏳ no working game build yet |

## What you need

- A Mac with Apple silicon (the build scripts assume macOS)
- CMake 3.25+, Ninja, Python 3, a JDK
- Android NDK (r29 used here), SDK Platform 35, Build Tools 35.0.0
- An arm64 device with Android 13+ and Vulkan
- **Your own copy of FIFA 14 for Xbox 360**

## Building

These are the steps as used on the development machine; they have not been
re-run from a clean checkout.

1. **SDK.** Clone the Android port (it carries the patched ReXGlue SDK; commit
   `b6c434af` was used) and apply the two patches of this repository:

   ```sh
   git clone https://github.com/viverdonck-star/fifaworldcup14android reference/fifaworldcup14android
   for p in patches/rexglue-sdk/*.patch; do
     git -C reference/fifaworldcup14android apply --directory=rexglue-sdk "$PWD/$p"
   done
   ```

   `0001` fixes the read position of `fopen("a+")` on Bionic, so the shader and
   pipeline cache survives between launches on Android. `0002` lets the SDK
   cross-compile for Android from macOS.

2. **Game files.** Copy from your own disc into `local_game/`: `default.xex`,
   `CardsDLLzf.xex.dll` and the `dlc/` modules listed in
   [`game/fifa14_manifest.toml`](game/fifa14_manifest.toml).

3. **Code generation.** Build the `rexglue` tool for the host
   (`cmake --preset mac-arm64` in the SDK), then generate `game/generated/`:

   ```sh
   rexglue codegen game/fifa14_manifest.toml
   python3 tools/table_register.py game/generated/*/*_register.cpp
   ```

   `tools/find_fifa14_hooks.py` finds the engine addresses again
   (`game/fixes/fifa14_addresses.h`) if your executable differs.

4. **SDK and game for Android.**

   ```sh
   NDK=$ANDROID_NDK_HOME
   SDK=$PWD/reference/fifaworldcup14android/rexglue-sdk
   FLAGS="-DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake
     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-33 -DANDROID_STL=c++_shared
     -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-march=armv8.2-a+fp16+dotprod"

   cmake -S $SDK -B $SDK/out/build/android-arm64 -G Ninja ${=FLAGS} \
     -DREXGLUE_USE_VULKAN=ON -DCMAKE_INSTALL_PREFIX=$SDK/out/install/android-arm64
   cmake --build $SDK/out/build/android-arm64 --target install

   cmake -S game -B game/out/android-arm64 -G Ninja ${=FLAGS} \
     -Drexglue_DIR=$SDK/out/install/android-arm64/lib/cmake/rexglue \
     -DCMAKE_FIND_ROOT_PATH=$SDK/out/install/android-arm64 \
     -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH -DREXGLUE_RECOMP_DEBUG_INFO=none
   cmake --build game/out/android-arm64
   ```

   (`${=FLAGS}` is zsh word splitting; in bash use `$FLAGS`.) The `rexglue`
   binary for the device cannot run on the Mac: in
   `game/generated/rexglue.cmake`, replace the `codegen` command with
   `${CMAKE_COMMAND} -E touch_nocreate` of the stamp file and drop its
   `DEPFILE` line, as `scripts/jeu-arm64.sh` in the Android port does.

5. **APK.** `bash android-app/build-android.sh` produces
   `android-app/build/fifa14-android-debug.apk`.

## Layout

| Folder | Contents |
| --- | --- |
| `game/` | CMake project, manifest, codegen config, host code (`src/`) and title fixes (`fixes/`) |
| `android-app/` | Java launcher, game activity, touch controls, APK scripts |
| `tools/` | Address finder and function table generator |
| `patches/` | Changes to the ReXGlue SDK |

## Legal

No game files, recompiled code, APKs or keys are distributed. FIFA 14 is © Electronic
Arts. Licences: [LICENSE](LICENSE) for this repository's own code,
[`licenses/`](licenses/) for the code it derives from.
