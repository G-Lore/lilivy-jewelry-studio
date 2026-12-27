#!/usr/bin/env bash
# check-translations.sh — every text of the interface has its translation in
# every language (CONTRIBUTING §Gates, ADR031). Needs no build.
#
#   scripts/check-translations.sh            # check, changing nothing
#   scripts/check-translations.sh --update   # bring the .ts files up to the
#                                            # source, new texts unfinished
#
# Exits 1 when, in a lilivy_<key>.ts, a text of the source is missing or not
# finished, or one is left that the source no longer has; when lupdate warns
# of the source, which is how it says that a `tr` ends up in the wrong
# context; when a translation, those in qt_<key>.ts included, is empty, has
# not the same places for values (`%1`) as its text, or is a plural (`%n`),
# which the program does not read; and when a file is not built into it.
# Exits 2 without the tools.
#
# LUPDATE overrides the binary (default: Ubuntu's qt6-l10n-tools, then
# whatever lupdate is on PATH).
set -euo pipefail

cd "$(dirname "$0")/.."

dir=src/ui/translations
# `core`, `geometry` and `render` have no Qt, and mark the texts of their
# errors with `core::marked` and `core::phrase` (message.hpp).
sources=(
	src/core src/geometry src/render src/ui
	-I src/core/include -I src/geometry/include -I src/render/include -I src/ui/include
	-tr-function-alias "QT_TRANSLATE_NOOP+=marked,QT_TRANSLATE_NOOP+=phrase"
	-source-language en -locations none
)

if [ -n "${LUPDATE:-}" ]; then
	lupdate=$LUPDATE
elif [ -x /usr/lib/qt6/bin/lupdate ]; then
	lupdate=/usr/lib/qt6/bin/lupdate
elif command -v lupdate >/dev/null 2>&1; then
	lupdate=lupdate
else
	echo "check-translations: lupdate not found (install qt6-l10n-tools)" >&2
	exit 2
fi

ours=("$dir"/lilivy_*.ts)

if [ "${1:-}" = "--update" ]; then
	"$lupdate" "${sources[@]}" -no-obsolete -ts "${ours[@]}"
	exit 0
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fail=0

# On copies, where lupdate marks what is new as unfinished and what is gone
# as vanished.
for file in "${ours[@]}"; do cp "$file" "$work/"; done
if ! "$lupdate" "${sources[@]}" -ts "$work"/*.ts >/dev/null 2>"$work/warnings"; then
	cat "$work/warnings" >&2
	echo "check-translations: lupdate failed" >&2
	exit 1
fi
if [ -s "$work/warnings" ]; then
	echo "check-translations: lupdate warns of the source:"
	cat "$work/warnings"
	fail=1
fi

# One message at a time: its state, then its text against its translation.
# shellcheck disable=SC2016 # the script is Perl's
if ! perl -e '
	use strict;
	use warnings;
	my $bad = 0;
	local $/;
	for my $path (@ARGV) {
		(my $name = $path) =~ s{.*/}{};
		open my $file, "<", $path or die "$path: $!\n";
		my $text = <$file>;
		my ($context, $count) = ("", 0);
		while ($text =~ m{<name>(.*?)</name>|<message(.*?)</message>}gs) {
			if (defined $1) { $context = $1; next; }
			my $message = $2;
			my ($source) = $message =~ m{<source>(.*?)</source>}s;
			my ($state, $made) = $message =~ m{<translation(.*?)(?:/>|>(.*?)</translation>)}s;
			$made //= "";
			my @wrong;
			push @wrong, $1 if $state =~ /type="(\w+)"/;
			push @wrong, "a plural" if $message =~ /^[^>]*numerus/ || $source =~ /%n/;
			if (!@wrong) {
				push @wrong, "empty" if $made eq "";
				my @places = map { join " ", sort /%L?\d+/g } $source, $made;
				push @wrong, "places for values differ" if $places[0] ne $places[1];
			}
			$count++;
			next if !@wrong;
			$bad++;
			print "$name: $context: \"$source\": ", join(", ", @wrong), "\n";
		}
		if (!$count) { $bad++; print "$name: no messages\n"; }
	}
	exit($bad ? 1 : 0);
' "$work"/*.ts "$dir"/qt_*.ts; then
	fail=1
fi

for file in "$dir"/*.ts; do
	if ! grep -q "translations/${file##*/}" src/ui/CMakeLists.txt; then
		echo "${file##*/}: not in src/ui/CMakeLists.txt, so not in the program"
		fail=1
	fi
done

if [ "$fail" -ne 0 ]; then
	echo "check-translations: the translations are not complete (CONTRIBUTING §Adding or translating a text)"
	exit 1
fi
echo "check-translations: ${#ours[@]} language(s) complete ($("$lupdate" -version 2>/dev/null))"
