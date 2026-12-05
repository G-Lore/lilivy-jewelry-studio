#!/usr/bin/env bash
# install-hooks.sh — point this checkout's git at .githooks/, and report what is
# actually active.
#
#   scripts/install-hooks.sh            # install (idempotent)
#   scripts/install-hooks.sh --check    # report only; non-zero if a guard is off
#
# Uses core.hooksPath rather than copying into .git/hooks, so a hook edit reaches
# every checkout through a normal pull instead of a re-run.
#
# Why this is not a formality: core.hooksPath is per-checkout LOCAL config, so a
# fresh clone — or a machine migration that did not carry .git/config — starts
# with every guard OFF and says nothing about it. That silence is the failure
# mode this script exists to make loud.
set -euo pipefail

cd "$(dirname "$0")/.."

want=".githooks"
check_only=false
[ "${1:-}" = "--check" ] && check_only=true

have="$(git config --get core.hooksPath || true)"
ff="$(git config --get pull.ff || true)"

status=0

if [ "$have" = "$want" ]; then
	echo "OK   core.hooksPath = $want"
else
	if $check_only; then
		echo "FAIL core.hooksPath is ${have:-unset} — the guards are NOT active." >&2
		echo "     Fix with: scripts/install-hooks.sh" >&2
		status=1
	else
		git config core.hooksPath "$want"
		echo "OK   core.hooksPath set to $want (was ${have:-unset})"
	fi
fi

# A merge into the default branch is the mistake that strands commits locally
# and leaks one track's work into the next branch's PR. `pull.ff only` turns it
# into a clear error at `git pull`, one step before anything is created.
if [ "$ff" = "only" ]; then
	echo "OK   pull.ff = only"
else
	if $check_only; then
		echo "FAIL pull.ff is ${ff:-unset} — a divergent pull would try to merge." >&2
		status=1
	else
		git config pull.ff only
		echo "OK   pull.ff set to only (was ${ff:-unset})"
	fi
fi

# ── TAG SIGNING — delete this block if this repo cuts no tags anybody pins ───
# Same failure shape as core.hooksPath above, which is why it lives here:
# `tag.gpgsign` is per-checkout LOCAL config, so a fresh clone — or a second
# machine — cuts UNSIGNED release tags in silence, and an unsigned tag is
# indistinguishable from a signed one until someone tries to verify it.
#
# CI's tag-verification step (CONTRIBUTING §Tags), commented out in ci.yml
# until the first release, will be the mechanical backstop. This is the part
# that stops the mistake being made in the first place.
#
# Scoped to repos that actually sign: this runs only once .github/allowed_signers
# holds a real key line. The file ships with a placeholder that "verifies
# nothing" (read its header), and a repo whose tags nobody pins is told there to
# delete it — so a --check that failed on either state would be red by design,
# which is how a check stops being read.
#
# The test matches the ONE part of a signers line that every shape has and no
# placeholder does: a key-type token followed by whitespace and a base64 blob.
# Every SSH public key blob begins `AAAA` (the four bytes encode the length of
# the type string that follows), while the shipped placeholder writes
# `ssh-ed25519 <AAAA...your-ed25519-public-key...>` — the `<` is what fails it.
#
# Two narrower tests were tried and were wrong in the dangerous direction, so do
# not "simplify" this back to either. Matching `namespaces=` assumes it comes
# first, which misses `valid-after="…",namespaces="git"`, `cert-authority,…` and
# the no-options form git's own documentation shows. Rejecting any line
# containing `<` misses every real key whose comment field is `Name <email>` —
# which is what the recipe in the allowed_signers header pastes in. Both then
# take the skip branch, leave signing unconfigured, and exit 0: the silent
# unsigned tag this block exists to prevent, produced by the guard.
signkey="${SSH_SIGNING_KEY:-$HOME/.ssh/id_ed25519.pub}"
want_signers=".github/allowed_signers"
signs_tags=false
if [ -f "$want_signers" ] && grep -vE '^[[:space:]]*(#|$)' "$want_signers" |
	grep -qE '(^|[[:space:]])(ssh-|sk-|ecdsa-)[A-Za-z0-9@.-]+[[:space:]]+AAAA'; then
	signs_tags=true
fi

if ! $signs_tags; then
	: # this repo does not sign tags — nothing to configure, nothing to report
elif [ -f "$signkey" ]; then
	for pair in "gpg.format=ssh" "user.signingkey=$signkey" \
		"tag.gpgsign=true" "gpg.ssh.allowedSignersFile=$want_signers"; do
		key=${pair%%=*}
		val=${pair#*=}
		cur="$(git config --get "$key" || true)"
		if [ "$cur" = "$val" ]; then
			echo "OK   $key = $val"
		elif $check_only; then
			echo "FAIL $key is ${cur:-unset} — release tags would not be signed." >&2
			echo "     Fix with: scripts/install-hooks.sh" >&2
			status=1
		else
			git config "$key" "$val"
			echo "OK   $key set to $val (was ${cur:-unset})"
		fi
	done
else
	# Guessing a key path would configure signing against a file that is not
	# there, and git only complains at `git tag` time — long after this script
	# said everything was fine.
	echo "FAIL no SSH signing key at $signkey — release tags cannot be signed." >&2
	echo "     Generate one (ssh-keygen -t ed25519), or point SSH_SIGNING_KEY at" >&2
	echo "     the public half, then re-run. The key must also be listed in" >&2
	echo "     $want_signers, or CI will reject the tags it signs." >&2
	status=1
fi

# THE EXEC-BIT CHECK, which is the whole reason --check exists in this shape.
# Git skips a non-executable hook *silently* — indistinguishable from a hook
# that passed — so a hook committed 100644 enforces nothing while looking
# installed. A working-tree chmod does not travel either; the mode has to be
# staged (`git update-index --chmod=+x`), which is what CI's executability step
# and README's setup checklist are for.
for hook in "$want"/*; do
	[ -f "$hook" ] || continue
	if [ -x "$hook" ]; then
		echo "OK   $(basename "$hook") is executable"
	else
		echo "FAIL $(basename "$hook") is NOT executable — git will skip it silently." >&2
		if $check_only; then
			status=1
		else
			chmod +x "$hook"
			echo "     -> fixed with chmod +x (stage it too: git update-index --chmod=+x $hook)"
		fi
	fi
done

if ! $check_only; then
	cat <<-'EOF'

		Active guards:
		  commit-msg        the commit-message grammar (CONTRIBUTING.md), AI disclosure shape
		  pre-merge-commit  refuses any merge commit, on any branch — history is linear
		  pre-commit        refuses to COMPLETE a refused merge, or a --squash merge
		  pre-push          refuses a direct push to the default branch and any
		                    pushed merge commit; then the fast gates
		  post-*            chain git-lfs (core.hooksPath shadows it otherwise)
		  pull.ff = only    a divergent pull errors instead of opening a merge
	EOF
	# Claimed ONLY when it is actually on. A summary that asserts an inactive
	# guard is worse than one that omits it: this block's whole job is to
	# report what is live, and an unsigned tag is indistinguishable from a
	# signed one until someone verifies it.
	if $signs_tags; then
		echo "  tag.gpgsign       tags are SSH-signed (CI verifies against allowed_signers)"
	else
		echo "  (tag signing off — $want_signers holds no real key line)"
	fi
	cat <<-'EOF'

		Not covered by any of them: `git merge --ff-only` moves the ref without
		creating a merge commit and pushes nothing, so it trips no hook at all.
		`git merge --squash` is caught by pre-commit, but only because it leaves
		a SQUASH_MSG behind. That is why the workflow says to rebase, never to
		merge, rather than relying on these.

		Bypass any of them once with SKIP_HOOKS=1.
	EOF
fi

exit "$status"
