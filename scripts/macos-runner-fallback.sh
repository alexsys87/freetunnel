#!/usr/bin/env bash
# The fallback for a macOS job that GitHub never gives a runner to.
#
# GitHub's hosted macOS arm64 runners (macos-15) run short at busy hours: a job
# waits about fifteen minutes, GitHub gives up on it ("The job was not acquired
# by Runner of type hosted even after multiple attempts"), and it ends
# cancelled with no runner and no step run. A tag pushed at such an hour
# published nothing. Build and Tests therefore have a copy of each macOS
# arm64 job that runs on an Intel runner (macos-15-intel), named like it with
# " on Intel" after the name, and run only when the arm64 job ended without a
# runner. This script decides that, and judges a run that needed it.
#
# usage:
#   macos-runner-fallback.sh watch <job name>
#     For a job of the same run, started beside the arm64 job. Waits until the
#     job named <job name> of this run attempt has a runner, or has ended
#     without one, and writes fallback=false or fallback=true to
#     $GITHUB_OUTPUT. A job that ran and failed is not given a fallback: the
#     same code would fail on Intel too.
#   macos-runner-fallback.sh passed <run id>
#     Exits 0 when every finished job of the run passed, a job that ended
#     without a runner counting as passed when "<its name> on Intel" passed.
#     Names the jobs that did not. Jobs still running are not judged, so the
#     release job can judge its own run.
# env: GH_TOKEN and GITHUB_REPOSITORY, as Actions provides them; watch also
#      GITHUB_RUN_ID, GITHUB_RUN_ATTEMPT and GITHUB_OUTPUT, and WAIT_MINUTES
#      (default 50) and POLL_SECONDS (default 30).
set -euo pipefail

usage() {
  echo "usage: macos-runner-fallback.sh watch <job name> | passed <run id>" >&2
  exit 2
}
[[ "$#" -eq 2 ]] || usage
mode="$1"
arg="$2"
repo="${GITHUB_REPOSITORY:?GITHUB_REPOSITORY is not set}"
poll="${POLL_SECONDS:-30}"

# The jobs of a run, as the API lists them, on stdout. Three attempts: an API
# hiccup should not decide anything, and a real permission error fails the same
# way three times.
jobs_json() {
  local path="$1" json attempt
  for attempt in 1 2 3; do
    if json="$(gh api -X GET "$path" -f per_page=100)"; then
      printf '%s\n' "$json"
      return 0
    fi
    if [[ "$attempt" -lt 3 ]]; then
      sleep "$poll"
    fi
  done
  return 1
}

# A job that ended without ever getting a runner: no runner named, no step run.
# A job skipped by its `if` looks the same, but it is "skipped", not this.
JQ_DEFS='
def stranded:
  .status == "completed"
  and (.conclusion == "cancelled" or .conclusion == "failure")
  and ((.steps // []) | length) == 0
  and ((.runner_name // "") == "");
def passed: .conclusion == "success" or .conclusion == "skipped" or .conclusion == "neutral";
'

case "$mode" in
  watch)
    run_id="${GITHUB_RUN_ID:?GITHUB_RUN_ID is not set}"
    attempt="${GITHUB_RUN_ATTEMPT:-1}"
    out="${GITHUB_OUTPUT:?GITHUB_OUTPUT is not set}"
    deadline=$(( $(date +%s) + ${WAIT_MINUTES:-50} * 60 ))
    while :; do
      if ! json="$(jobs_json "repos/$repo/actions/runs/$run_id/attempts/$attempt/jobs")"; then
        echo "::error title=Cannot read the jobs::could not list the jobs of run $run_id (does the job have actions: read?)"
        exit 1
      fi
      # One word: absent, waiting, ran or stranded.
      state="$(jq -r --arg name "$arg" "$JQ_DEFS"'
        [.jobs[] | select(.name == $name)] | last
        | if . == null then "absent"
          elif stranded then "stranded"
          elif ((.runner_name // "") != "") or ((.steps // []) | length) > 0 or .status == "completed" then "ran"
          else "waiting" end' <<<"$json")"
      case "$state" in
        ran)
          echo "$arg got a runner (or was skipped): no Intel fallback."
          echo "fallback=false" >> "$out"
          exit 0 ;;
        stranded)
          echo "::warning title=No macOS arm64 runner::$arg ended without a runner; its Intel copy runs instead."
          echo "fallback=true" >> "$out"
          exit 0 ;;
      esac
      if [[ "$(date +%s)" -ge "$deadline" ]]; then
        echo "::error title=Still waiting::$arg had neither a runner nor an end after ${WAIT_MINUTES:-50} minutes ($state)."
        exit 1
      fi
      echo "$arg: $state…"
      sleep "$poll"
    done
    ;;
  passed)
    if ! json="$(jobs_json "repos/$repo/actions/runs/$arg/jobs?filter=latest")"; then
      echo "::error title=Cannot read the jobs::could not list the jobs of run $arg (does the job have actions: read?)"
      exit 1
    fi
    # A run whose jobs cannot be seen has not shown that it passed.
    if ! jq -e '(.jobs // []) | length > 0' >/dev/null <<<"$json"; then
      echo "Run $arg lists no jobs."
      exit 1
    fi
    # Every finished job that did not pass, unless it was stranded and its
    # Intel copy passed. An Intel copy that did not pass is excused when the
    # job it stands in for passed: it was not needed.
    bad="$(jq -r "$JQ_DEFS"'
      [.jobs[] | select(.status == "completed")] as $jobs
      | (reduce $jobs[] as $j ({}; .[$j.name] = $j)) as $by
      | $jobs[]
      | select(passed | not)
      | if (.name | endswith(" on Intel")) then
          select((($by[.name | rtrimstr(" on Intel")] // {}) | .conclusion) != "success")
        else
          select((stranded and ((($by[.name + " on Intel"] // {}) | .conclusion) == "success")) | not)
        end
      | "  \(.name): \(.conclusion)\(if stranded then " (no runner)" else "" end)"' <<<"$json")"
    if [[ -n "$bad" ]]; then
      echo "Run $arg has jobs that did not pass:"
      printf '%s\n' "$bad"
      exit 1
    fi
    if jq -e "$JQ_DEFS"'any(.jobs[]; stranded)' >/dev/null <<<"$json"; then
      echo "Run $arg passed, a macOS job on its Intel runner."
    else
      echo "Run $arg passed."
    fi
    ;;
  *)
    usage ;;
esac
