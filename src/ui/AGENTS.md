# Panel

## Ownership

- `panel_pages.cpp` renders routing settings from the host's view. Keep the production and preview host implementations in sync when the panel contract changes.

## Local Contracts

- While Game bypass is active, show its direct output, keep its output picker available, and hide the inactive Game cable picker.
- Show incoming noise suppression on Routing → Chat only when the host reports a supported Chat bridge; otherwise show the availability hint. Keep it separate from the microphone control.
- Remember the last selected OpenChatMix Equalizer channel. During bypass the Game tab remains selectable but shows only the bypass notice; do not edit or undo Game EQ from that tab or show the notice on other channels. Headset EQ is independent.
