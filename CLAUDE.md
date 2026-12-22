# Kessen III PC (PS2 static recompilation)

Native PC port of Kessen III (Koei, PS2, 2004, SLUS-21119), built by statically recompiling the game's
executable with PS2Recomp (our fork, from Kessen II). Game files come from the player's own disc.
Sibling projects: Kessen II (`D:\Kessen II`, the template; read its CLAUDE.md and docs/agents/symptoms.md) and
Kessen I (`F:\Kessen\k1proj`). Rules and KB: `D:\Tools\ai-home\recomp-references\kb\consoles\ps2.md`, `kb\publishers\koei.md`.

## Hard rules
- **Content boundary.** Never commit game data: no ISO, ELF, IRX, BIN files, no assets or extracted text/images, no
  disassembly, no generated (recompiled) code. `game/`, `generated/`, `work/` are gitignored.
  `tools/content-check.sh` is the pre-commit hook (`sh tools/install-hooks.sh`); never `--no-verify`.
- **Never hand-edit generated code.** Fixes go in the analysis/recompiler config (TOML), the runtime/override layer,
  or our PS2Recomp fork as separate commits. Fixup scripts assert their own end state.
- **Runtime headers are an ABI** (`ps2xRuntime/include`): a change means a clean full rebuild; never stop one halfway.
- **Licenses.** PS2Recomp is GPL-3.0, so this project is GPL-3.0. Credit every borrowed idea in THIRD_PARTY_NOTICES.
- Free AI tools (Codex, Gemini, Groq, OpenRouter): content rule in the user's global SOP (Codex reviewer exception).
- Commits Claude contributed to carry a `Co-Authored-By: Claude` line. Commits stay local; no pushes until the user says.
- Ask before any game launch or test run (the user's SOP), except under Auto Mode.

## Layout (grows as we build)
- `docs/plan.md` plan and measured facts; `docs/research.md` known-blockers survey; `docs/agents/symptoms.md` bug table.
- `external/PS2Recomp` fork (local clone of Kessen II's, branch kessen2-next); kzvu/kzgs/kzspu2/pcsx2 to be added from Kessen II.
- `tools/` copied from Kessen II (content check, SOP guard hook, Ghidra scripts, py pipeline); Kessen-II-specific
  names in them must be reviewed before use.
- `work/game/` extracted ELF, IRX modules (local only).

## Game facts
See docs/plan.md.
