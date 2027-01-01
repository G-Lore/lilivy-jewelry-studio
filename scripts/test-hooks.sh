#!/usr/bin/env bash
# test-hooks.sh — run the git hooks against messages and pushes whose verdict
# is known: .githooks/commit-msg on the grammar of CONTRIBUTING.md §Commit
# messages, and .githooks/pre-push through a real `git push` to a throwaway
# remote. CI runs it (hygiene.yml); run it after changing either hook.
#
#   scripts/test-hooks.sh
#
# Everything happens in a temporary directory: this checkout and your git
# configuration are neither read nor written.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd -P)"
hook="$root/.githooks/commit-msg"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/test-hooks.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/home/.config" GIT_CONFIG_NOSYSTEM=1
export GIT_CONFIG_GLOBAL="$tmp/home/.gitconfig"
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@example.invalid
export GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@example.invalid
unset SKIP_HOOKS COMMIT_MSG_STORED GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
unset GIT_CONFIG_COUNT GIT_CONFIG_PARAMETERS GIT_TEMPLATE_DIR
mkdir -p "$HOME"
: >"$GIT_CONFIG_GLOBAL"

ran=0
failed=0
# verdict <accepts|refuses> <what> <status of the hook>
verdict() {
	ran=$((ran + 1))
	local got=accepts
	[ "$3" -eq 0 ] || got=refuses
	[ "$got" = "$1" ] && return
	echo "test-hooks: $2: expected the hook that $1, and it $got" >&2
	failed=$((failed + 1))
}

# message <accepts|refuses> <what> <the message, in printf's %b escapes>
message() {
	local status=0
	printf '%b' "$3" >"$tmp/message"
	"$hook" "$tmp/message" >"$tmp/output" 2>&1 || status=$?
	verdict "$1" "$2" "$status"
}

# stored <accepts|refuses> <what> <the message>: as CI reads it from git.
stored() {
	export COMMIT_MSG_STORED=1
	message "$@"
	unset COMMIT_MSG_STORED
}

# ── The grammar ─────────────────────────────────────────────────────────────
message accepts 'a tag, a summary and the house trailers' \
	'ui: Dock the panel\n\nWhy.\n\nCloses: #12\nAssisted-by: Claude Code (claude-opus-5-6)\n'
message accepts 'a subject with no tag' 'Add a README\n'
message accepts 'an identifier that opens the summary' 'core: gem_table() keeps its order\n'
message refuses 'a Conventional Commits tag' 'feat(ui): Dock the panel\n'
message refuses 'two tags' 'ui: dock: Dock the panel\n'
message refuses 'a lower-case summary' 'ui: dock the panel\n'
message refuses 'a period at the end of the subject' 'ui: Dock the panel.\n'
message refuses 'a second line that is not blank' 'ui: Dock the panel\nand more\n'
message refuses 'Closes: with no issue' 'ui: Dock the panel\n\nCloses: twelve\n'
message refuses 'Assisted-by: with no model' 'ui: Dock the panel\n\nAssisted-by: Claude Code\n'

message accepts 'comments round the message' \
	'\n# A comment.\nui: Dock the panel\n# Another.\n\nWhy.\n'
message refuses 'a fault under a comment' '# A comment.\nui: dock the panel\n'
stored refuses 'a stored subject that opens with #' '#12 dock the panel.\n'

# ── A tool is not an author; a person, or a sentence, is not a tool ─────────
message refuses 'a tool by its address' \
	'ui: Dock it\n\nCo-Authored-By: Claude <noreply@anthropic.com>\n'
message refuses 'a name that is all there is' \
	'ui: Dock it\n\nCo-authored-by: Claude <claude@users.noreply.github.com>\n'
stored refuses 'a tool under a subject that opens with #' \
	'#12 Dock the panel\n\nCo-Authored-By: Claude <noreply@anthropic.com>\n'
message refuses 'a tool by its name' \
	'ui: Dock it\n\nCo-authored-by: Claude Code <someone@example.invalid>\n'
message refuses 'a tool by a model of its own' \
	'ui: Dock it\n\nCo-authored-by: GPT-5 <someone@example.invalid>\n'
message refuses 'a bot' \
	'ui: Dock it\n\nCo-authored-by: some-agent[bot] <1+some-agent[bot]@users.noreply.github.com>\n'
message refuses 'a footer that names a tool' \
	'ui: Dock it\n\nWhy.\n\nGenerated with [Claude Code](https://example.invalid)\n'
message accepts 'a person' \
	'ui: Dock it\n\nCo-authored-by: Claude Monet <monet@example.org>\n'
message accepts "a person whose address holds a tool's name" \
	'ui: Dock it\n\nCo-authored-by: Jane Doe <jane@egptech.org>\n'
message accepts 'a sentence on what a cursor does' \
	'ui: Dock it\n\nThe shape is generated with the cursor held still.\n'

# ── Git's own subjects ──────────────────────────────────────────────────────
message accepts 'a revert as git writes it' 'Revert "ui: dock it."\n\nIt broke the dock.\n'
message accepts 'a fixup of a subject that breaks the rules' 'fixup! ui: dock it.\n'
message refuses 'a subject that only opens with Revert' 'Revert the dock.\n'
message refuses 'a revert with a tool as co-author' \
	'Revert "ui: Dock it"\n\nWhy.\n\nCo-Authored-By: Claude <noreply@anthropic.com>\n'
message refuses 'a fixup with a tool as co-author' \
	'fixup! ui: Dock it\n\nCo-Authored-By: Claude <noreply@anthropic.com>\n'

# ── pre-push, through git itself ────────────────────────────────────────────
# The format check the hook also runs is a stand-in that fails while a file
# named `unformatted` exists; CLANG_FORMAT is set so that the hook runs it on
# a machine with no clang-format too.
export CLANG_FORMAT=stand-in
git init -q --bare -b master "$tmp/remote"
git init -q -b master "$tmp/work"
cd "$tmp/work"
mkdir .githooks scripts
cp "$root/.githooks/pre-push" .githooks/
printf '#!/bin/sh\n[ ! -e unformatted ]\n' >scripts/check-format.sh
chmod +x scripts/check-format.sh
git remote add origin "$tmp/remote"
git commit -q --allow-empty -m 'Start'
git push -q origin master
git config core.hooksPath .githooks

# push <accepts|refuses> <what> <refspec>
push() {
	local status=0
	git push -q origin "$3" >"$tmp/output" 2>&1 || status=$?
	verdict "$1" "$2" "$status"
}
git switch -q -c wip/one
git commit -q --allow-empty -m 'One'
touch unformatted
push refuses 'a tree that fails the format check' wip/one
rm unformatted
push accepts 'a branch of ordinary commits' wip/one
push refuses 'a push to master' wip/one:master
git switch -q -c wip/two master
git commit -q --allow-empty -m 'Two'
git merge -q --no-ff -m "Merge branch 'wip/one'" wip/one
push refuses 'a merge commit' wip/two
push accepts 'a deletion' :wip/one

echo "test-hooks: $((ran - failed)) of $ran cases as expected"
[ "$failed" -eq 0 ]
