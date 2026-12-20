# Application source

## Ownership

- `main.cpp` coordinates Windows endpoint ownership, bridge routing, and per-app mixing. `audio_bridge.cpp` and `session_mixer.cpp` implement bridge and session gains respectively.
- `settings.*` owns persisted INI settings; `i18n.*` has matching English, Ukrainian, Turkish, and German text tables.

## Local Contracts

- In virtual mode, Game bypass preserves the configured Game cable but omits it from the active plan. Game receives session gain on its physical output; Chat requires its own cable and receives bridge gain.
- Incoming Chat noise suppression is opt-in and applies only in the Chat bridge, before plugins and mix gain. `noise_processor.*` shares RNNoise and the Strong voice gate with the microphone, but each stream owns separate DSP state. Missing or unsupported Chat processing never blocks playback.
- Only managed virtual sources may be disabled. Save and confirm the complete hybrid default-device recovery record before taking ownership. Replay unfinished recovery on startup even if routing is off; leave newer manual defaults alone.
- Keep the old Game cable available during bypass. Persist app-policy ownership before setting either Windows role, and resolve owned policies even when their old endpoint is no longer bound to the mixer.

## Child DOX Index

- `ui/AGENTS.md` covers panel pages and host integration.
