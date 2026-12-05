# ADR005: Sub-agent tiers are model families, chosen by the named agent

- Status: Accepted
- Date: 2026-12-05

## Context

Assistant sessions delegate work to sub-agents, and the only lever for which
model a sub-agent runs on is the per-agent Markdown frontmatter in
`~/.claude/agents/`; there is no `settings.json` key for it. A frontmatter
`model:` can name a full dated model ID or a family alias, and an agent that
names none inherits the session's model, the most expensive tier.

## Decision

Each agent definition names a model *family*: `haiku` for `Explore` and
`grunt` (sweeps and text-or-data mechanical work, never code-touching
refactors), `sonnet` for `implementer-fast`, `opus` for `implementer`,
`debugger`, `code-reviewer` and `security-reviewer`, `fable` for `Plan`,
`architect` and `design`. The alias resolves to the family's current release.
A call names the agent (`subagent_type`) and the tier comes with it; a bare
`model:` override is for one case, bulk fan-out of a catch-all agent at a
cheaper tier than the session's, because parallel top-tier agents hit the
session limit before finishing.

The roster lives at user scope, so it holds in every checkout without a
per-repo step. A repository that needs to diverge overrides it in its own
`.claude/agents/` and records that in an ADR.

- **Rejected dated model IDs:** every model generation would become an edit
  across every agent file.
- **Rejected one coding agent for everything:** settled, low-risk work needs
  a cheap lane, which `implementer-fast` is.

## Consequences

A new model generation needs no edit. Quality over tokens: a defect avoided at
implementation is cheaper than the review rounds it costs, so core work goes
to the `opus` implementer, not the cheaper one. Definitions load once per
session, so an edit needs a restart. The `/code-review` skill is a different
mechanism from the `code-reviewer` agent: its model is not observable from
the session, so an Opus-pinned review means the agent, called directly.
