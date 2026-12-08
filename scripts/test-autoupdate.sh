#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# test-autoupdate.sh - exercise tools/ember-autoupdate.sh without a network.
#
# The updater decides whether a Steam launch quietly replaces the injected
# payload, so the cases that matter are the boring ones: a normal update, a
# throttle, a bad hash, a downgrade and an install that predates version
# stamping. All of those must leave the files on disk exactly as they were.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
UPDATER="$REPO_ROOT/tools/ember-autoupdate.sh"

PASS=0; FAIL=0
ok()  { echo "  ok   - $*"; PASS=$((PASS+1)); }
bad() { echo "  FAIL - $*" >&2; FAIL=$((FAIL+1)); }

[ -f "$UPDATER" ] || { echo "missing $UPDATER" >&2; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# ── fake release ───────────────────────────────────────────────────────────
FAKE="$WORK/fake"
mkdir -p "$FAKE/stage" "$FAKE/bin"

printf '\177ELF\002\001\001 fake payload\n' >"$FAKE/stage/ember-core.so"
printf 'new library-inject\n' >"$FAKE/stage/ember-library-inject.so"
tar -czf "$FAKE/asset.tar.gz" -C "$FAKE/stage" .
(cd "$FAKE" && sha256sum asset.tar.gz | awk '{print $1 "  asset.tar.gz"}' >asset.tar.gz.sha256)

write_manifest() { # $1 = tag, $2 = sha (default: the asset's)
	local tag="$1" sha="${2:-}"
	[ -n "$sha" ] || sha="$(cut -d' ' -f1 "$FAKE/asset.tar.gz.sha256")"
	cat >"$FAKE/manifest.json" <<EOF
{"schema":1,"tag":"$tag","version":"${tag#v}","artifact":"ember-$tag-x86_64-linux.tar.gz","size":1,"sha256":"$sha"}
EOF
}

write_api() { # $1 = tag
	cat >"$FAKE/release.json" <<EOF
{"tag_name":"$1"}
EOF
}

cat >"$FAKE/bin/curl" <<'EOF'
#!/bin/sh
url=""
for arg in "$@"; do url="$arg"; done
case "$url" in
	*/releases/latest/download/ember-manifest.json)
		[ -f "$FAKE_DIR/manifest.json" ] || exit 22
		cat "$FAKE_DIR/manifest.json" ;;
	*api.github.com*/releases/latest) cat "$FAKE_DIR/release.json" ;;
	*.tar.gz.sha256) cat "$FAKE_DIR/asset.tar.gz.sha256" ;;
	*.tar.gz) cat "$FAKE_DIR/asset.tar.gz" ;;
	*) exit 22 ;;
esac
EOF
chmod 755 "$FAKE/bin/curl"
export FAKE_DIR="$FAKE"
export PATH="$FAKE/bin:$PATH"

# ── helper: fresh install dir ──────────────────────────────────────────────
new_install() { # $1 = recorded version ('' for none)
	local dir="$WORK/install$RANDOM"
	mkdir -p "$dir/backup"
	printf 'old ember\n' >"$dir/ember-core.so"
	printf 'old library-inject\n' >"$dir/ember-library-inject.so"
	[ -n "${1:-}" ] && printf '%s\n' "$1" >"$dir/version"
	printf '%s' "$dir"
}

run_updater() { # $1 = emberdir, rest = env pairs
	local dir="$1"; shift
	env HOME="$WORK/home" EMBERDIR="$dir" EMBER_STATE_DIR="$WORK/state$RANDOM" \
	    EMBER_AUTOUPDATE_INTERVAL=0 EMBER_AUTOUPDATE_REPO=fake/repo "$@" \
	    sh "$UPDATER"
}

echo "== a newer release replaces the payload"
write_manifest v9.9
DIR="$(new_install 1.0)"
run_updater "$DIR"
grep -q 'fake payload' "$DIR/ember-core.so" && ok "ember-core.so replaced" || bad "ember-core.so not replaced"
grep -q 'new library-inject' "$DIR/ember-library-inject.so" && ok "inject library replaced" || bad "inject library not replaced"
[ "$(cat "$DIR/version" 2>/dev/null)" = "9.9" ] && ok "version stamped 9.9" || bad "version not stamped"
ls -d "$DIR"/backup/autoupdate-* >/dev/null 2>&1 && ok "old payload backed up" || bad "no backup"
grep -q 'payload updated 1.0 -> 9.9' "$WORK"/state*/autoupdate.log 2>/dev/null \
	&& ok "update logged" || bad "update not logged"

echo "== no manifest falls back to the API"
rm -f "$FAKE/manifest.json"
write_api v9.9
DIR="$(new_install 1.0)"
run_updater "$DIR"
grep -q 'fake payload' "$DIR/ember-core.so" && ok "payload updated from the API" || bad "API fallback did not update"

echo "== same version does nothing"
write_manifest v9.9
DIR="$(new_install 9.9)"
run_updater "$DIR"
grep -q 'old ember' "$DIR/ember-core.so" && ok "payload untouched" || bad "payload changed"

echo "== throttle stops an immediate re-check"
write_manifest v9.9
DIR="$(new_install 1.0)"
STATE="$WORK/throttle-state"
env HOME="$WORK/home" EMBERDIR="$DIR" EMBER_STATE_DIR="$STATE" \
    EMBER_AUTOUPDATE_INTERVAL=3600 EMBER_AUTOUPDATE_REPO=fake/repo sh "$UPDATER"
grep -q 'fake payload' "$DIR/ember-core.so" && ok "first run updated" || bad "first run did not update"
printf 'old again\n' >"$DIR/ember-core.so"
printf '1.0\n' >"$DIR/version"
env HOME="$WORK/home" EMBERDIR="$DIR" EMBER_STATE_DIR="$STATE" \
    EMBER_AUTOUPDATE_INTERVAL=3600 EMBER_AUTOUPDATE_REPO=fake/repo sh "$UPDATER"
grep -q 'old again' "$DIR/ember-core.so" && ok "second run throttled" || bad "second run ignored the throttle"

echo "== a bad hash leaves the install alone"
write_manifest v9.9 "$(printf '%064d' 0)"
DIR="$(new_install 1.0)"
run_updater "$DIR"
grep -q 'old ember' "$DIR/ember-core.so" && ok "payload untouched" || bad "payload replaced anyway"
[ "$(cat "$DIR/version" 2>/dev/null)" = "1.0" ] && ok "version untouched" || bad "version moved"
grep -q 'sha256 mismatch' "$WORK"/state*/autoupdate.log 2>/dev/null \
	&& ok "mismatch logged" || bad "mismatch not logged"

echo "== opt-out is honoured"
write_manifest v9.9
DIR="$(new_install 1.0)"
run_updater "$DIR" EMBER_NO_AUTOUPDATE=1
grep -q 'old ember' "$DIR/ember-core.so" && ok "payload untouched" || bad "payload replaced"

echo "== an install without a version stamp is left alone"
write_manifest v9.9
DIR="$(new_install '')"
run_updater "$DIR"
grep -q 'old ember' "$DIR/ember-core.so" && ok "payload untouched" || bad "payload replaced"
grep -q 'no version recorded' "$WORK"/state*/autoupdate.log 2>/dev/null \
	&& ok "reason logged" || bad "reason not logged"

echo "== an older release never downgrades the install"
write_manifest v1.0
DIR="$(new_install 9.9)"
run_updater "$DIR"
grep -q 'old ember' "$DIR/ember-core.so" && ok "payload untouched" || bad "payload downgraded"

echo "== wrapper and installer wire the updater up"
grep -q 'ember-autoupdate.sh' "$REPO_ROOT/setup.sh" \
	&& ok "setup.sh mentions the updater" || bad "setup.sh does not install it"
grep -q 'ember-autoupdate.sh' "$REPO_ROOT/scripts/package.sh" \
	&& ok "the release zip carries the updater" || bad "package.sh leaves the updater out"
grep -q 'EMBER_NO_AUTOUPDATE' "$REPO_ROOT/setup.sh" \
	&& ok "wrapper honours the opt-out" || bad "wrapper ignores the opt-out"

echo
if [ "$FAIL" -ne 0 ]; then
	echo "test-autoupdate: $PASS passed, $FAIL failed" >&2
	exit 1
fi
echo "test-autoupdate: all $PASS passed"
