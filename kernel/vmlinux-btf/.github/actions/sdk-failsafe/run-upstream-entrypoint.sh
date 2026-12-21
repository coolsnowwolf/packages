#!/usr/bin/env bash
# Run the pinned upstream gh-action-sdk entrypoint against the failsafe image.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENTRYPOINT="${SCRIPT_DIR}/entrypoint.sh"
WORKSPACE="${GITHUB_WORKSPACE:?GITHUB_WORKSPACE is required}"
: "${SDK_IMAGE:?SDK_IMAGE is required}"
[ -f "$ENTRYPOINT" ] || { echo "Missing vendored entrypoint: $ENTRYPOINT" >&2; exit 1; }

OWNER_REFERENCE="$(dirname "$WORKSPACE")"
restore_ownership() {
  sudo chown -R --reference="$OWNER_REFERENCE" "$WORKSPACE" || true
}
trap restore_ownership EXIT

# Upstream runs as uid/gid 1000 (buildbot) with the checkout mounted at /artifacts and /feed.
sudo chown -R 1000:1000 "$WORKSPACE"

env_args=()
for name in BUILD BUILD_LOG EXTRA_FEEDS FEEDNAME IGNORE_ERRORS KEY_BUILD PRIVATE_KEY \
            NO_DEFAULT_FEEDS NO_REFRESH_CHECK NO_SHFMT_CHECK PACKAGES INDEX V; do
  if [ -n "${!name+x}" ]; then
    env_args+=(--env "$name")
  fi
done

docker run --rm \
  --entrypoint /entrypoint.sh \
  "${env_args[@]}" \
  -v "${ENTRYPOINT}:/entrypoint.sh:ro" \
  -v "${WORKSPACE}:/artifacts" \
  -v "${WORKSPACE}:/feed" \
  "$SDK_IMAGE"
