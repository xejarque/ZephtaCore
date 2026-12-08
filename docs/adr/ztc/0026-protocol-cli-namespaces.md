# ADR 0026 — Namespaces for Zephtacore CLI commands

Status: accepted. Supersedes ADR 0014 for 1.18.2-ztc.3.

## Context

The `z.` CLI mixed verb-prefixed settings and bare actions. Protocol prefixes already distinguish MeshCore and Meshtastic extensions.

## Decision

- Use `mt.*` for Meshtastic, `mc.*` for MeshCore extensions including virtual rooms, and `zc.*` for shared firmware commands.
- Read a setting with its bare name and change it by appending a value. Run actions by name with any arguments they require. Give an action and its configuration distinct keys, for example `mt.nodeinfo` and `mt.nodeinfo.interval`.
- `help` lists the namespaces and `help <key>` shows usage and child keys.
- Preserve the names and behavior of MeshCore commands and those ZephCore already provides outside these namespaces.

## Consequences

The firmware uses the new command syntax. The web configurator selects the syntax supported by the connected firmware and retains the command-independent version 1 backup format. Settings in `prefs.json` retain their existing keys.
