# PokeAnimation Download and Storage

## Supported Platforms

The package targets Emery and Gabbro, which provide up to 1 MB of per-app persistent storage. The C SDK still limits each `persist_write_data()` value to 256 bytes, so downloaded assets are split into records.

## Download Flow

The companion loads Pokémon entries from `pokemon-manifest.json`. Entries may provide an `apng_url` or a `frame_manifest_url`. For frame manifests, the companion downloads each PNG frame and sends its bytes and delay through AppMessage. For APNG URLs, it decodes frames on the phone and uses the same frame-transfer protocol. A raw PNG transfer remains available as a fallback.

The watch buffers one incoming frame, writes it to 256-byte persistent records when complete, and releases that frame's transfer buffer before receiving the next. A staging header and per-frame metadata allow interrupted writes to be discarded; the sequence becomes playable only after all frames are stored and the header is committed as ready. Playback reads the selected PNG frame from persistence on demand. The raw-image fallback is also stored in bounded records.

On launch, the watch validates and restores the last committed frame sequence or raw image. If a valid cached asset exists, it avoids asking the companion to download it again. A storage write failure aborts the new sequence and leaves it uncommitted.

## Build and Smoke Test

```bash
pebble build
pebble install --emulator gabbro --vnc
pebble screenshot /tmp/pokeanimation.png --emulator gabbro --vnc --no-open
```

Verify that the watch shows the downloaded animation and that its frame counter advances. Exit and relaunch the app to verify the saved sequence is restored. Repeat on Emery hardware or emulator; the current runtime smoke test was performed on Gabbro.

## Done

- Restrict builds to Emery and Gabbro; account for the 1 MB app storage limit and 256-byte maximum persisted record.
- Transfer and persist downloaded frame sequences in bounded records, restore committed data on launch, and start playback from stored frames.
- Build passes for both targets. On Gabbro, UPNG decoded the Oshowatt APNG into 295 frames and the fresh sequence started from persisted storage.
- Preserve PNG alpha during UPNG frame conversion. A fresh Gabbro screenshot confirms the sprite background is transparent, and runtime logs show the corrected sequence advancing through frames.

## Remaining Verification

- Relaunch the app after the corrected transfer and confirm the persisted animation still has transparency.
- Run the runtime smoke test on Emery hardware or emulator.
- Exercise a selection change during an active animation and confirm the completed replacement is committed correctly.
- Test a sequence near the available storage limit and confirm a failed write does not mark partial data ready.
- Verify selection changes and app updates preserve or clear stored records as intended on both target platforms.
