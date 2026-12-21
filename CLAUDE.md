@AGENTS.md

## Claude Code notes

- Skills: `.claude/skills` links to `.agent/skills`, so the skills above load as Claude
  Code skills. Use them by name (upstream-sync, expose-upstream-feature, build-and-test,
  writing-tests, upstream-coupling).
- Cold builds take about 20 minutes and `tools/lx test parity` about 15: run them with
  `run_in_background` and wait for the notification instead of polling.
- Redirect long output to a scratch file and read its tail or `grep` it; `tools/lx`
  already writes build output to `build/<preset>.log` and prints only errors.
- The shell may have zsh `noclobber`: overwrite files with the Write tool or `>|`.
- `upstream/AGENTS.md` describes upstream's own workflow (its presets, `tools/dev-container`).
  Here, use `tools/lx` instead: it adds the luxir-lib hook those commands lack.
