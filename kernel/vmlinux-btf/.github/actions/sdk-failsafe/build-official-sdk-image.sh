#!/usr/bin/env bash
# Rebuild the exact openwrt/sdk release locally from the official SDK tarball.
# Base image, /builder layout and cleared entrypoint mirror openwrt/docker.
set -euo pipefail

ARCH="${1:?Usage: build-official-sdk-image.sh ARCH VERSION LOCAL_IMAGE}"
VERSION="${2:?Missing OpenWrt release version}"
LOCAL_IMAGE="${3:?Missing local image tag}"

UPSTREAM_URL="${UPSTREAM_URL:-https://downloads.openwrt.org}"
BASE_IMAGE="ghcr.io/openwrt/buildbot/buildworker-v3.11.8:v21@sha256:fcebfe9792fa5db122d68fe781c5e45af7abf1ab5968ed1e040b48663aea1528"

[[ "$VERSION" =~ ^[0-9]+[.][0-9]+[.][0-9]+$ ]] || { echo "Invalid stable OpenWrt version: $VERSION" >&2; exit 1; }

# First target registered for each package architecture in openwrt/docker.
case "$ARCH" in
  x86_64)              TARGET="x86/64" ;;
  aarch64_generic)     TARGET="armsr/armv8" ;;
  aarch64_cortex-a53)  TARGET="bcm27xx/bcm2710" ;;
  aarch64_cortex-a72)  TARGET="bcm27xx/bcm2711" ;;
  aarch64_cortex-a76)  TARGET="bcm27xx/bcm2712" ;;
  *) echo "Unsupported SDK architecture: $ARCH" >&2; exit 1 ;;
esac

WORK_DIR="${RUNNER_TEMP:-/tmp}/openwrt-sdk-failsafe/${ARCH}-${VERSION}"
RELEASE_URL="${UPSTREAM_URL%/}/releases/${VERSION}/targets/${TARGET}"
mkdir -p "$WORK_DIR"

echo "Building ${LOCAL_IMAGE} from ${RELEASE_URL}."

SUMS_FILE="${WORK_DIR}/sha256sums"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors --connect-timeout 20 --max-time 180 \
  "${RELEASE_URL}/sha256sums" -o "${SUMS_FILE}.part"
mv -f "${SUMS_FILE}.part" "$SUMS_FILE"

VERSION_RE="${VERSION//./[.]}"
mapfile -t SDK_ENTRIES < <(
  tr -d '\r' < "$SUMS_FILE" |
    grep -E "[ *]openwrt-sdk-${VERSION_RE}-.*Linux-x86_64[.]tar[.](xz|zst)$" |
    awk '{ print $1 " " $2 }'
)
if [ "${#SDK_ENTRIES[@]}" -ne 1 ]; then
  echo "Expected exactly one x86_64-host SDK archive for ${VERSION} in ${TARGET}, found ${#SDK_ENTRIES[@]}." >&2
  exit 1
fi
read -r EXPECTED_SHA ARCHIVE_NAME <<< "${SDK_ENTRIES[0]}"
ARCHIVE_NAME="${ARCHIVE_NAME#\*}"
[[ "$EXPECTED_SHA" =~ ^[0-9a-f]{64}$ ]] || { echo "Malformed SDK checksum: $EXPECTED_SHA" >&2; exit 1; }
[[ "$ARCHIVE_NAME" != */* && -n "$ARCHIVE_NAME" ]] || { echo "Malformed SDK archive name: $ARCHIVE_NAME" >&2; exit 1; }

ARCHIVE="${WORK_DIR}/${ARCHIVE_NAME}"
verify_archive() {
  local path="$1"
  [ -s "$path" ] || return 1
  printf '%s  %s\n' "$EXPECTED_SHA" "$path" | sha256sum --check --status -
}
if ! verify_archive "$ARCHIVE"; then
  rm -f "$ARCHIVE" "${ARCHIVE}.part"
  curl -fL --retry 6 --retry-delay 3 --retry-all-errors --connect-timeout 20 --max-time 1800 \
    "${RELEASE_URL}/${ARCHIVE_NAME}" -o "${ARCHIVE}.part"
  if ! verify_archive "${ARCHIVE}.part"; then
    echo "Official SDK archive checksum mismatch for ${ARCHIVE_NAME}." >&2
    rm -f "${ARCHIVE}.part"
    exit 1
  fi
  mv -f "${ARCHIVE}.part" "$ARCHIVE"
fi
echo "Verified official SDK archive: ${ARCHIVE_NAME}"

DOCKERFILE="${WORK_DIR}/Dockerfile"
cat > "$DOCKERFILE" <<'DOCKERFILE_EOF'
ARG BASE_IMAGE
FROM ${BASE_IMAGE}

ARG SDK_ARCHIVE
LABEL org.openwrt.sdk.initialized="1"
USER root
COPY ${SDK_ARCHIVE} /tmp/openwrt-sdk.tar.zst
RUN set -eu; \
    tar -xf /tmp/openwrt-sdk.tar.zst --strip=1 --no-same-owner -C /builder; \
    rm -f /tmp/openwrt-sdk.tar.zst /builder/setup.sh; \
    test -x /builder/scripts/feeds; \
    test -f /builder/feeds.conf.default; \
    chown -R buildbot:buildbot /builder

USER buildbot
WORKDIR /builder
ENV UPSTREAM_URL=https://downloads.openwrt.org
# The buildworker base has an ENTRYPOINT; official SDK images clear it.
ENTRYPOINT []
CMD ["/bin/bash"]
DOCKERFILE_EOF

DOCKER_BUILDKIT=1 docker build \
  --platform linux/amd64 \
  --progress=plain \
  --build-arg "BASE_IMAGE=${BASE_IMAGE}" \
  --build-arg "SDK_ARCHIVE=${ARCHIVE_NAME}" \
  --tag "$LOCAL_IMAGE" \
  --file "$DOCKERFILE" \
  "$WORK_DIR"

[ "$(docker image inspect --format '{{ index .Config.Labels "org.openwrt.sdk.initialized" }}' "$LOCAL_IMAGE")" = "1" ]
echo "Built ${LOCAL_IMAGE} from official OpenWrt ${VERSION} artifacts."
