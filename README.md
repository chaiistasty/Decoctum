# Decoctum Client

> [!NOTE]
> **Decoctum v0.3.1 is coming soon.** The current release, [v0.3.0](https://github.com/chaiistasty/Decoctum/releases/tag/v0.3.0), still requires your own Minecraft Java Edition 26.4.1 files.

Decoctum Client (TeaClient) is an independent, GPL-3.0-only fork of [Prism Launcher 11.1.1](https://github.com/PrismLauncher/PrismLauncher/tree/11.1.1). It preserves Prism's native C++/Qt launcher and adds local Horizon Rust instances.

## Horizon 26.4.1 · 0.3.0

Select **Add Instance → Horizon (Rust Edition)** and leave the build folder empty. Decoctum installs the pinned platform engine, verifies its SHA-256 and prepares resources from your own Minecraft installation. The full package includes a fallback for interrupted downloads. Choose the optional precompiled WebAssembly collection to play without installing Rust. See the [setup guide and differences from 26.3](docs/modding/26.4.1.md).

[Downloads and source](https://github.com/chaiistasty/Decoctum/releases) · [Build instructions](BUILDING.md) · [Third-party notices](THIRD_PARTY_NOTICES.md)

The launcher uses your own Minecraft Java Edition resources. Back up your worlds before upgrading. Local player names work for local play and compatible LAN servers. Authenticated servers still require authentication. No Minecraft resources, player data or project API credentials are bundled.

The 26.4.1 collection uses portable .hmod files. The older .hnmod format requires a separate 26.3 installation. The launcher and independent extensions each retain their own licenses. See the [setup guide](docs/modding/26.4.1.md) for noncommercial mod terms and changes in feature support.
