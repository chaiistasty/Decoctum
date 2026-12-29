# Third-party notices

Decoctum Client is an independent fork of Prism Launcher 11.1.1. The fork is GPL-3.0-only; retain LICENSE, COPYING.md and file-level notices. Prism incorporates MultiMC, PolyMC and other contributors' work; the upstream credits and licensing documents remain authoritative for that work. The About dialog preserves upstream attribution.

Qt is used under its applicable open-source licenses. Native dependency licenses and notices are included by upstream packages and must accompany distributions as required. See the bundled notices and the accompanying source release.

Each macOS bundle uses Qt 6.8.3 with a locally rebuilt Cocoa platform plugin. Its source-level table-cell ownership adaptation, upstream reference, exact source digest and build project are in `patches/README.md` and `scripts/qt-cocoa-fix/`. Qt source copyright and license notices are retained; this patch does not change Qt's licensing.

Horizon 26.4.1 (revision a397cae) is distributed unchanged as a separate LGPL-3.0 program. Its source and release signatures are available with the [downloads](https://github.com/chaiistasty/Decoctum/releases/tag/v0.3.0). This integration starts an installed Horizon executable; it does not relicense or embed Minecraft resources. Minecraft game files and player data remain outside this repository. No affiliation with Prism Launcher, Mojang or Microsoft is claimed.

The 0.2 development adapter reuses Horizon's MIT-licensed launcher core as a separate Rust process. Its isolated Intel toolchain, strict-build, pack-order and Metal-selection source changes are under `patches/horizon-*.patch`; the original Horizon MIT notice must accompany the adapter and modified engine. The Decoctum adapter source under `native/horizon-tools` is GPL-3.0-only. Original Inventory Care source has its own MIT license under `native/mods/inventory-care`.

Community native mods and resource packs keep their individual licenses. Registry metadata or a successful install does not grant asset redistribution permission. The 102-entry research and pack inspection are compatibility evidence, not bundled third-party game content.

The geometric Decoctum cup/steam/saucer mark was authored for this fork; its SVG source and rendered platform icons are under GPL-3.0-only with this project.
