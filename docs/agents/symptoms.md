# Kessen III symptoms

| Symptom (player words) | Usual cause, file, function | First cheap check | Status |
|---|---|---|---|
| Boot loops in a file-open (sceCdSearchFile) for MOVIE.BIN | MOVIE.BIN is on DVD layer 1, its own ISO9660 volume (PVD at layer-0 size, LBAs relative to layer1-start-16); Support.h findIsoFile(layer1) | log `[sceCdSearchFile:ok]` for \MOVIE.BIN;1 (lsn 0x234b00) | fixed 2026-12-21 (fork 9dbbf47) |
| `missing-target` JALR/J into a 2-instruction thunk or tiny leaf function | code Ghidra did not list (vtable thunks, `jr ra; nop` leaves) | `tools/py/find_orphan_code.py` then regenerate | fixed 2026-12-21 (orphan scan, +272 functions) |
| Second intro movie freezes the game (guest_vps -> 0, IOP 96%, `[iop:longwait] thevent 10 rpc_sid=0x4b534e48 fn=181`) | movie 2 carries TWO audio tracks (`ff a1 00 00` / `ff a1 00 01`); host fed both to the one stream callback, header text hit the ADPCM flag byte (0x53='S'), loop-end at half buffer, no SPU2 IRQ, ring full, EE blocked in fn181; fix = filter audio packets by the registered channel (MPEG.cpp) | `PS2X_MPEG_AUDIO_LOG=1`: `[mpeg:addstr]` channel vs `[mpeg:audiopkt]` channel; `PS2X_IOP_RING=68d34` ring `used` | fixed 2026-12-21 (fork 9dbbf47) |
