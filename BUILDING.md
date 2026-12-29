# Build Decoctum 0.3.0

Use a C++20 toolchain, Qt 6 (Core, Widgets, NetworkAuth, OpenGL, Test, XML, Concurrent), CMake, Ninja, ECM, cmark, libqrencode, toml++, libarchive with liblzma and zlib, and JDK 17 for the Java bootstrap libraries. The release tree includes libnbtplusplus. The launcher needs no API credentials for local Horizon play. To offer authenticated Java services, configure your own client IDs.

On Ubuntu 24.04 use build-essential cmake ninja-build extra-cmake-modules pkg-config scdoc qt6-base-dev libqt6networkauth6-dev libqt6opengl6-dev libarchive-dev cmark libcmark-dev libqrencode-dev zlib1g-dev gamemode-dev libgamemode0 libxcb-cursor-dev libtomlplusplus-dev openjdk-17-jdk-headless.

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_LTO=OFF -DBUILD_TESTING=ON -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build build --target man JavaCheck NewLaunch NewLaunchLegacy decoctum HorizonTools HorizonInstance HorizonUi HorizonLaunchSpec HorizonDistributionSmoke
    mkdir -p "$HOME/.cache/decoctum-tests"
    DECOCTUM_TEST_TMPDIR="$HOME/.cache/decoctum-tests" QT_QPA_PLATFORM=offscreen ctest --test-dir build -R '^Horizon' --output-on-failure
    DESTDIR="$PWD/dist" cmake --install build

See .github/workflows/build.yml for Windows CLANG64 dependencies and the exact mod build. On macOS use Qt 6.8.3, CMAKE_OSX_DEPLOYMENT_TARGET=12.0 and CMAKE_OSX_ARCHITECTURES=x86_64 or arm64, with a local installation prefix. See patches/README.md for the Cocoa fix. Install the rebuilt platform plugin before signing.

## Engine and collection

Horizon is distributed as a standalone executable archive. The pinned upstream engine and its source are attached to this release. No Minecraft files are required to run the distribution smoke test. Use build/HorizonDistributionSmoke with two absolute path arguments, the directory of the platform archive and the directory of the built collection.

Keep the archive intact and copy the matching engine archive plus collection.json and all .hmod files to Contents/Resources/decoctum-horizon on macOS, decoctum-horizon beside decoctum.exe on Windows, or /usr/share/decoctum/horizon on Linux. Sign the macOS bundle after this step. The legacy Intel adapter for 26.3 is separate from the 26.4.1 runtime.

## Packaging notes

The [Windows and mod jobs](.github/workflows/build.yml) assemble the DLLs and verify each module. The [Ubuntu job](.github/workflows/linux.yml) builds a clean native launcher. Each launcher archive includes the same collection files, the matching platform archive and third-party notices. Keep the original engine filenames and compare against the SHA-256 constants in launcher/horizon/HorizonDistribution.cpp. Build-specific diagnostic programs are used by the verification workflow and excluded from the launcher packages.

On Windows place portable.txt beside decoctum.exe. Include the Qt Schannel plugin for downloads. On Ubuntu install the Qt platform plugins, libxcb-cursor0 and dependencies from dpkg-shlibdeps. The .deb uses dpkg-deb --root-owner-group. On macOS thin frameworks and plugins to match the executable with lipo, move Contents/MacOS/jars to Contents/Resources/jars and symlink it back with a relative link. Sign with codesign --force --deep --sign - before using ditto -c -k --norsrc --keepParent. Extract the finished archive and verify its signature with codesign --verify --strict --deep.

All release packages include the Horizon and mod licenses. The Intel version also carries the legacy 26.3 adapter whose original source, build instructions and notices are in the [0.2 source package](https://chaiistasty-decoctum-downloads.vercel.app/decoctum-client-0.2.0-source.tar.gz). Keep those files with any redistribution of that adapter.
