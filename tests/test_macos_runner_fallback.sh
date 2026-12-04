#!/usr/bin/env bash
# Tests for scripts/macos-runner-fallback.sh, which decides in Build and Tests
# whether a macOS arm64 job that never got a runner is run again on Intel, and
# judges a run that needed that. Its real runs only come when GitHub runs out
# of macOS runners, so it is tested here, against a stand-in gh that answers
# from fixtures; nothing reaches GitHub.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCRIPT="$ROOT/scripts/macos-runner-fallback.sh"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

# Answers `gh api -X GET repos/<repo>/actions/runs/<id>/.../jobs …` with
# $FIXTURES/jobs.<n>.json on its n-th call, or with the last fixture once they
# run out, and logs every call. $FIXTURES/fail makes it fail.
mkdir -p "$TMP/bin"
cat > "$TMP/bin/gh" <<'EOF'
#!/usr/bin/env bash
set -eu
printf '%s\n' "$*" >> "$FIXTURES/calls.log"
n=$(( $(cat "$FIXTURES/count" 2>/dev/null || echo 0) + 1 ))
echo "$n" > "$FIXTURES/count"
if [ -e "$FIXTURES/fail" ]; then
  echo "gh: HTTP 403: Resource not accessible by integration" >&2
  exit 1
fi
f="$FIXTURES/jobs.$n.json"
[ -e "$f" ] || f="$(ls "$FIXTURES"/jobs.*.json | sort -V | tail -1)"
cat "$f"
EOF
chmod +x "$TMP/bin/gh"

# job <name> <status> <conclusion as JSON> <runner name> <steps>
job() {
  local steps="[]"
  [[ "$5" -gt 0 ]] && steps='[{"name":"Set up job","status":"completed"}]'
  printf '{"name":"%s","status":"%s","conclusion":%s,"runner_name":%s,"steps":%s}' \
    "$1" "$2" "$3" "$4" "$steps"
}
# jobs [job...] > fixture
jobs() {
  local IFS=,
  printf '{"total_count":%d,"jobs":[%s]}\n' "$#" "$*"
}

ARM='Build (freetunnel-macos-universal)'
INTEL='Build (freetunnel-macos-universal) on Intel'
LINUX='Build (freetunnel-linux-x86_64)'
stranded() { job "$ARM" completed '"cancelled"' '""' 0; }
queued() { job "$ARM" queued null null 0; }
running() { job "$ARM" in_progress null '"GitHub Actions 1000012034"' 1; }

out=""
rc=0
fresh() {
  rm -rf "$TMP/f"
  mkdir -p "$TMP/f"
  : > "$TMP/f/output"
}
script() {
  rc=0
  out="$(PATH="$TMP/bin:$PATH" FIXTURES="$TMP/f" GITHUB_REPOSITORY=owner/repo \
         GITHUB_RUN_ID=77 GITHUB_RUN_ATTEMPT=2 GITHUB_OUTPUT="$TMP/f/output" \
         WAIT_MINUTES="${WAIT:-5}" POLL_SECONDS=0 \
         bash "$SCRIPT" "$@" 2>&1)" || rc=$?
}
fail=0
# expect <case> <exit status> <ERE the output must match>
expect() {
  if [[ "$rc" -ne "$2" ]] || ! grep -qE -- "$3" <<<"$out"; then
    echo "FAIL: $1: exit $rc (wanted $2), output must match /$3/:"
    printf '    %s\n' "${out//$'\n'/$'\n'    }"
    fail=1
  else
    echo "ok: $1"
  fi
}
# output <case> <the line $GITHUB_OUTPUT must hold, or nothing>
output() {
  if [[ "$(cat "$TMP/f/output")" != "$2" ]]; then
    echo "FAIL: $1: GITHUB_OUTPUT holds '$(cat "$TMP/f/output")', wanted '$2'"
    fail=1
  fi
}
calls() { cat "$TMP/f/count"; }

# ---------------------------------------------------------------- watch
fresh
jobs "$(running)" "$(job "$LINUX" queued null null 0)" > "$TMP/f/jobs.1.json"
script watch "$ARM"
expect "a job with a runner needs no fallback" 0 "got a runner"
output "  and says so" "fallback=false"
grep -q "repos/owner/repo/actions/runs/77/attempts/2/jobs" "$TMP/f/calls.log" \
  || { echo "FAIL: not this run attempt's jobs:"; cat "$TMP/f/calls.log"; fail=1; }

fresh
jobs "$(job "$LINUX" queued null null 0)" > "$TMP/f/jobs.1.json"
jobs "$(queued)" > "$TMP/f/jobs.2.json"
jobs "$(queued)" > "$TMP/f/jobs.3.json"
jobs "$(stranded)" > "$TMP/f/jobs.4.json"
script watch "$ARM"
expect "waits for the job, then for its end without a runner" 0 "Intel copy runs instead"
output "  and asks for the fallback" "fallback=true"
[[ "$(calls)" -eq 4 ]] || { echo "FAIL: asked $(calls) times, wanted 4"; fail=1; }

fresh
jobs "$(job "$ARM" completed '"failure"' '"GitHub Actions 1000012034"' 1)" > "$TMP/f/jobs.1.json"
script watch "$ARM"
expect "a job that ran and failed gets no fallback" 0 "no Intel fallback"
output "  and says so" "fallback=false"

fresh
jobs "$(job "$ARM" completed '"skipped"' null 0)" > "$TMP/f/jobs.1.json"
script watch "$ARM"
expect "a skipped job gets no fallback" 0 "no Intel fallback"
output "  and says so" "fallback=false"

fresh
jobs "$(queued)" > "$TMP/f/jobs.1.json"
WAIT=0 script watch "$ARM"
expect "gives up on a job that neither starts nor ends" 1 "neither a runner nor an end"
output "  and asks for nothing" ""

fresh
jobs "$(running)" > "$TMP/f/jobs.1.json"
touch "$TMP/f/fail"
script watch "$ARM"
expect "an API error decides nothing" 1 "could not list the jobs of run 77"
output "  and asks for nothing" ""
[[ "$(calls)" -eq 3 ]] || { echo "FAIL: asked $(calls) times, wanted 3"; fail=1; }

# ---------------------------------------------------------------- passed
ok_linux="$(job "$LINUX" completed '"success"' '"r"' 1)"
release="$(job "Publish release" in_progress null '"r"' 1)"

fresh
jobs "$ok_linux" "$(job "$ARM" completed '"success"' '"r"' 1)" \
  "$(job "$INTEL" completed '"skipped"' null 0)" "$release" > "$TMP/f/jobs.1.json"
script passed 5
expect "every job passed, the running one aside" 0 "Run 5 passed\.$"
grep -q "repos/owner/repo/actions/runs/5/jobs?filter=latest" "$TMP/f/calls.log" \
  || { echo "FAIL: not the run's latest jobs:"; cat "$TMP/f/calls.log"; fail=1; }

fresh
jobs "$ok_linux" "$(stranded)" "$(job "$INTEL" completed '"success"' '"r"' 1)" > "$TMP/f/jobs.1.json"
script passed 5
expect "a job without a runner is saved by its Intel copy" 0 "on its Intel runner"

fresh
jobs "$ok_linux" "$(stranded)" "$(job "$INTEL" completed '"cancelled"' '""' 0)" > "$TMP/f/jobs.1.json"
script passed 5
expect "but not when the Intel copy had no runner either" 1 "on Intel: cancelled \(no runner\)"
expect "  and names the arm64 job too" 1 "macos-universal\): cancelled \(no runner\)"

fresh
jobs "$ok_linux" "$(stranded)" "$(job "$INTEL" completed '"skipped"' null 0)" > "$TMP/f/jobs.1.json"
script passed 5
expect "nor when the Intel copy did not run" 1 "macos-universal\): cancelled"

fresh
jobs "$ok_linux" "$(job "$ARM" completed '"failure"' '"r"' 1)" \
  "$(job "$INTEL" completed '"success"' '"r"' 1)" > "$TMP/f/jobs.1.json"
script passed 5
expect "a job that ran and failed is not saved by an Intel copy" 1 "macos-universal\): failure$"

fresh
jobs "$ok_linux" "$(job "$ARM" completed '"success"' '"r"' 1)" \
  "$(job "$INTEL" completed '"failure"' '"r"' 1)" > "$TMP/f/jobs.1.json"
script passed 5
expect "an Intel copy that failed beside a job that passed was not needed" 0 "Run 5 passed"

fresh
jobs "$(job "$LINUX" completed '"cancelled"' '""' 0)" > "$TMP/f/jobs.1.json"
script passed 5
expect "any other job without a runner fails the run" 1 "linux-x86_64\): cancelled \(no runner\)"

fresh
jobs "$ok_linux" "$(job "Render bundle icons" completed '"failure"' '"r"' 1)" > "$TMP/f/jobs.1.json"
script passed 5
expect "any other failure fails the run" 1 "Render bundle icons: failure"

fresh
jobs > "$TMP/f/jobs.1.json"
script passed 5
expect "a run that lists no jobs did not pass" 1 "lists no jobs"

fresh
jobs "$ok_linux" > "$TMP/f/jobs.1.json"
touch "$TMP/f/fail"
script passed 5
expect "an API error is not a pass" 1 "could not list the jobs of run 5"

script frobnicate 5
expect "an unknown mode is refused" 2 "usage:"

exit "$fail"
