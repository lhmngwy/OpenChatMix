# OpenChatMix

## Purpose

OpenChatMix is a C++20 Win32 tray app for audio mixing, routing, and headset control.

## Ownership

- Root build and packaging files, user guides in `README.md` and `docs/`, assets, and GitHub templates.
- `third_party/` holds vendored RNNoise and VST3 interfaces; keep local app changes out of vendored code.
- `tools/` holds the panel preview and supporting scripts and utilities; `CONTRIBUTING.md` documents the preview build.

## Verification

- Build on Windows with MSVC using `build.bat`, then `tools\preview\build.bat`. Both builds should be warning-free.
- Use the preview to check panel changes; use real Windows audio endpoints to check default-device ownership, app routing, mixing, and latency. The preview does not exercise live routing.

## Child DOX Index

- `src/AGENTS.md` covers the app source and audio routing.
