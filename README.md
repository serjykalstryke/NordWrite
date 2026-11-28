# Nord Write

The native writing application for NordOS.

Nord Write provides writing, project management, document
storage, appearance customization and Nord Cloud integration.

## Products

- Nord Write: the standalone desktop application.
- TypewriterOS: an appliance operating system consuming Nord Write
  through a versioned dependency and its own product profile.

## Building

Stage the compatible Cutefish Toolkit SDK and pinned Python
runtime in inputs/.

Run:

    python3 distribution/build-nord-packages

The default product profile is profiles/desktop.json.

Distributions may provide their own product profile and
filesystem layout extension.
