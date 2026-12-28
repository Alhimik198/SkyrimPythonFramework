# This machine (AEGIS)

- Game: `X:\LastriumApp\SKYRIM AEGIS`, AE 1.6.1170, MO2 portable in `MO2`, profile Default. Interface EleriumUI + EleriumMenuFramework (F1), dialogue by Dragonborn Voice Over. Language Russian.
- Answer the user in Russian, plainly and shortly. In the game say each step through `tell(...)` (EleriumUI feed).
- **Restarting the game is always allowed**, also while the user plays: one line in the feed before closing.
- **Never close MO2. Never touch the installation legacy-build-9.**
- `enblocal.ini` (60 fps cap), `enbseries.ini`, `EleriumUI.ini` and the user's HUD presets are theirs: single keys, back afterwards. The working `EleriumUI.ini` is the one in `mods\Elerium UI\SKSE\Plugins`.
- Usual test save: `Save7_43BC30F5_0_D0B2D0B0D180D0B5D0BDD0BDD0B8D0BA_WhiterunBanneredMare_000008_20261225213451_1_1` (The Bannered Mare). Saves here have no value (the user, 2026-12-28: the build exists for testing mods): no safety saves, no questions, no loading back; delete your own `spf_test_*` afterwards.
- The user's own SPF scripts live in the MO2 mod `PyScr`. Never overwrite them.
- During tests send pictures that show who does what. No high game speeds.
- No perfectionism, few tokens: stop at "good enough" and say what is left. Fix the algorithm, not the single case by hand.
- Who writes code: complicated changes the project's executor session, simple exact edits Antigravity (agent-bridge), audits always Antigravity.
- Every commit is pushed at once (see `D:\SKSE_dev\CLAUDE.md`). GitHub CLI: `C:\Users\Alhimik\AppData\Local\Programs\GitHub CLI\gh.exe`, not in PATH.
- Benches in Whiterun: forge `0xc430a`, armour `0x2056c`, grindstone `0x16d07`, tanning `0x2056a`, smelter `0x10e391`; Dragonsreach: enchanter `0xfe0e5dcd`, alchemy `0x10d982`, spit `0xdccc7`. Bandit `0x39CF5` is essential here, `0x39CF6` is not.
- Papyrus functions of all installed mods: in the SPF repository `python -m tools.gen_papyrus_index --find "words"`.
- Source of these skills: `D:\SKSE_dev\SkyrimPythonFramework\skills` and `skills_local`. Change them there, then `python -m tools.install_skills`. A new lesson useful for any mod goes into the skill, facts about one project into memory.
