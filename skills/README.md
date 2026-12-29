# Skills for AI assistants

Instructions that teach Claude (and other assistants that read `SKILL.md` folders) to use The Elder Python Scrolls well.

| Skill | What it teaches |
|---|---|
| `skyrim-control` | to see the running game, drive the character, direct NPCs, run Python in the game, write scripts |
| `skyrim-mod-testing` | to install a build, restart the game, check a mod, measure, read crash logs, report |

The connection itself is a separate step: Shift+F5 in the game, tab **AI Assistant**.

## Install

**The easy way:** Shift+F5 in the game, tab **AI Assistant**, button **Install the skills**. Then start a new session.

**By hand:** copy both folders into `%USERPROFILE%\.claude\skills` (Claude Code), `%USERPROFILE%\.agents\skills` (Codex) or `%USERPROFILE%\.cursor\skills` (Cursor) and start a new session.

**Claude Desktop, claude.ai:** pack a folder into a zip and add it on the page of skills in the settings. Only `skyrim-control` is of use there: the other one needs a terminal.

For `skyrim-mod-testing` copy `local.example.json` to `local.json` in its folder and set the path of Mod Organizer 2.
