# Nord Write

**A native writing studio for creative work.**

Nord Write is a writing and manuscript development application
developed by Nord Software.

Designed for novelists, poets, essayists and other writers,
Nord Write combines a focused writing environment with project
organization, manuscript formatting, reference material and
optional document synchronization.

Built with C++20 and Nord Toolkit, Nord Write uses the Nord
SoftGlass design language to create a calm, tactile writing
environment without sacrificing functionality.

## Download

### Nord Write 0.4.1 — Nord Foundation 0.1

| Product | Download |
| --- | --- |
| Nord Write for Linux AMD64 | [Desktop package](https://github.com/serjykalstryke/NordWrite/releases/download/write-3b41d6b76994/nord-write_0.4.1%2Bgit3b41d6b76994_amd64.deb) |
| Nord Cloud reference server | [Server package](https://github.com/serjykalstryke/NordWrite/releases/download/write-3b41d6b76994/nordos-cloud_0.4.1%2Bgit3b41d6b76994_amd64.deb) |
| TypewriterOS | [Bootable operating system](https://github.com/serjykalstryke/TypewriterOS/releases/tag/v0.4.2) |

[Release notes](https://github.com/serjykalstryke/NordWrite/releases/tag/write-3b41d6b76994) |
[SHA-256 checksums](https://github.com/serjykalstryke/NordWrite/releases/download/write-3b41d6b76994/write-3b41d6b76994.sha256)

The current desktop release targets Debian 13 AMD64 with a
compatible graphical environment.

Nord Write has also been compiled, installed and executed
natively on NordOS.

This is a development preview.

## Writing philosophy

Nord Write is designed around the creative process rather than
traditional office-document workflows.

The manuscript remains the center of the experience. Project
navigation, reference material and formatting controls remain
discoverable without overwhelming the writing surface.

Nord Write follows the Nord Software principles of:

- Function over form.
- Native graphical applications.
- Human-centered interaction.
- Accessible and discoverable controls.
- Purposeful visual richness.
- Local-first computing.
- User autonomy.

Writing does not require an internet connection, cloud account
or artificial intelligence service.

## Writing and project organization

Nord Write provides:

- Native visual manuscript editing.
- Project-based organization of writings.
- Configurable project modules.
- Novel, poetry and other writing project presets.
- Manuscript and reference material organization.
- Paragraph styles and text formatting.
- Local document storage and autosave.
- Local revision history and recovery.
- Document import and export.
- Project personalization.
- Adaptive floating interface panels.
- Optional Nord Cloud synchronization.

Project types establish useful starting configurations rather
than limiting which tools a writer may use.

A poetry project, for example, can include character references
or other modules normally associated with fiction.

Advanced publishing workflows, structured reference tools and
additional document formats remain areas for future development.

## Focus Mode

Focus Mode creates an immersive fullscreen writing environment.

Its purpose is to remove unrelated desktop distractions while
preserving access to the manuscript, formatting controls,
project navigation and relevant writing tools.

The writer should not have to leave the writing environment
simply to access another section of a project.

TypewriterOS extends this philosophy to the operating system
itself, providing a dedicated writing appliance built around
Nord Write.

The degree of desktop isolation available in standalone
Focus Mode depends on the host environment.

## Nord SoftGlass

Nord Write is a pilot application for the Nord SoftGlass
design language.

Its visual identity combines:

- Calm paper-like manuscript surfaces.
- Frosted navigational panels.
- Molded translucent controls.
- Recessed symbols and text.
- Functional internal illumination.
- Tactile interaction and responsive motion.
- Expressive but restrained natural colors.

The approved Nord theme families are Boreal, Arctic and Tundra,
with light and dark appearances.

Application appearance and document typography are distinct.
Changing the interface theme should not unintentionally alter
the author's manuscript formatting.

Nord Write includes Lora typography and native rich-text
editing through Nord Toolkit.

## Supported platforms

| Platform | Status |
| --- | --- |
| NordOS | Native development and execution validated |
| TypewriterOS | Integrated into the released writing appliance |
| Linux | Debian 13 AMD64 desktop package available |
| Windows | Application port planned |
| macOS | Application port planned |

Nord Toolkit 1.0 Preview 1 provides SDKs for Linux, Windows
and macOS.

This establishes the cross-platform foundation for Nord Write.
Platform-specific application integration, packaging and
validation remain necessary before distributing additional
desktop builds.

Nord Write is intended to remain one application codebase
across its supported environments.

## Nord Cloud

Nord Cloud is the shared online service infrastructure being
developed for Nord Software.

Its initial proof of concept focuses on:

- Shared cloud accounts.
- Document storage.
- Synchronization between writing clients.
- Server-side document revisions.
- Preservation of competing document changes.
- A browser-accessible companion editor.

The initial target is a shared writing library accessible
from TypewriterOS and the standalone Nord Write application.

The existing reference server is optional and can be deployed
privately. There is no public managed Nord Cloud service
included with this release.

Cloud synchronization is not a replacement for independent
backups. The reference service does not provide end-to-end
encryption, and complete project synchronization and public
account recovery remain development objectives.

Nord Cloud is intended to evolve into an independent service
supporting additional Nord Software products, including
future general cloud storage and media services.

See [cloud documentation](cloud/README.md).

## Architecture

Nord Write separates application responsibilities from
operating-system integration.

| Area | Responsibility |
| --- | --- |
| Native editor | Manuscript editing and presentation |
| Project model | Projects, modules and writing organization |
| Local library | Document persistence and revision history |
| Nord Toolkit | Controls, layout, typography and rendering |
| Nord Cloud clients | Optional account and document synchronization |
| Product profiles | Deployment-specific configuration |
| Distribution tooling | Application and reference server packaging |

On NordOS, Nord Write participates in the operating system's
User Space and Application Space architecture.

Authorized document exports use the Nord User API where
supported.

Standalone builds use the platform integration appropriate
to their host operating system.

## Development

The current application is implemented using C++20,
Nord Toolkit, SQLite and an optional Python-based cloud
service.

Stage the compatible native Nord Toolkit SDK and pinned
Python runtime in the inputs directory.

Build the distribution packages:

    python3 distribution/build-nord-packages

The default desktop product profile is:

    profiles/desktop.json

Operating system distributions may supply their own product
profiles and filesystem layout integrations.

The released Nord Write 0.4.1 build uses an earlier native
Nord Toolkit SDK revision. The portable Toolkit 1.0 Preview 1
release is not an automatic replacement for that pinned
application build dependency.

## Related projects

- [NordOS](https://github.com/serjykalstryke/NordOS)
- [Nord Toolkit](https://github.com/serjykalstryke/NordToolkit)
- [TypewriterOS](https://github.com/serjykalstryke/TypewriterOS)

Nord Write owns the shared writing application.
TypewriterOS owns its operating-system image and appliance
integration.

Nord Cloud is currently developed alongside Nord Write,
with an independent service project intended in the future.

## Development status

Nord Write is under active development.

Version 0.4.1 enables native visual manuscript editing by
default and corresponds to the application revision used
in the hardware-validated Nord Foundation milestone.

Future development includes expanded writing tools,
cross-platform desktop distribution, deeper SoftGlass
integration and continued development of Nord Cloud.

## License

See [LICENSE](LICENSE) for licensing terms.

Nord Write and its dependencies retain their respective
license and attribution requirements.
