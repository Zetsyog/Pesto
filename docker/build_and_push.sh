#!/usr/bin/env bash

set -euo pipefail

DOCKERFILE="docker/${1:-debian.dockerfile}"

# Configuration
REGISTRY="${CI_REGISTRY_IMAGE}"
# Default to empty if not set, script will fail gracefully if not provided

# Extract GitLab Environment Variables

BRANCH="${CI_COMMIT_BRANCH:-anonymous}"
TAG="${CI_COMMIT_TAG:-}"
SHORT_SHA="${CI_COMMIT_SHORT_SHA:-}"
SOURCE="${CI_PIPELINE_SOURCE:-}"

# Helper function to log
log() {
    echo "[$(date '+%Y-%m-%d %H:%M:%S')] $1"
}

# 1. Determine the Primary Tag
# PESTO_IMAGE_KIND=release (release:image job): the user-facing image, tagged with the version.
# Anything else is a CI test image (Debug + sanitizers) and never takes a version tag.
KIND="${PESTO_IMAGE_KIND:-ci}"
PRIMARY_TAG=""
PUSH_LATEST=false
LATEST_TAG=""

if [ -n "$TAG" ] && [ "$KIND" = "release" ]; then
    # Case: Release image on a tag push (e.g. registry/pesto:v1.0.0)
    PRIMARY_TAG="${REGISTRY}:${TAG}"
    log "Detected release build. Tagging as '${PRIMARY_TAG}'."
    case "$TAG" in
    *-*) log "Pre-release tag '${TAG}': no 'latest'." ;;
    *)
        LATEST_TAG="${REGISTRY}:latest"
        PUSH_LATEST=true
        ;;
    esac
elif [ -n "$TAG" ]; then
    # Case: CI test image on a tag pipeline (e.g. registry/pesto/ci:v1.0.0)
    PRIMARY_TAG="${REGISTRY}/ci:${TAG}"
    log "Detected tag pipeline (CI image). Tagging as '${PRIMARY_TAG}'."
elif [ "$SOURCE" = "merge_request_event" ]; then
    # Case: Merge Request
    # Logic: branch-sha-mr (e.g., feature-xyz-abc123-mr)
    PRIMARY_TAG="${REGISTRY}/mr:${BRANCH}-${SHORT_SHA}"
    log "Detected MR event. Tagging as '${PRIMARY_TAG}' (no latest)."
else
    # Case: Branch Push / schedule / web (no tag, not MR)
    # Logic: branch-sha (e.g., feature-xyz-abc123)
    PRIMARY_TAG="${REGISTRY}:${BRANCH}-${SHORT_SHA}"
    log "Detected branch pipeline. Tagging as '${PRIMARY_TAG}'."
fi

# Validate that we have a tag to push
if [ -z "$PRIMARY_TAG" ]; then
    log "ERROR: Could not determine a valid primary tag. Exiting."
    exit 1
fi

log "Building and pushing image: ${PRIMARY_TAG}"

# 2. Build the Image
# Assuming you have a Dockerfile in the root.
# If you use Nix to build the image first, adjust this command.
# CI test images stop at the `build` stage (tests need the build tree); the release image
# is the slim `release` stage. Dockerfiles without stages (pluto) build as before.
# (Runs under `sh` in CI: no bash arrays.)
TARGET_ARGS=""
if grep -qE '^FROM .* AS build$' "${DOCKERFILE}"; then
    if [ "$KIND" = "release" ]; then TARGET_ARGS="--target release"; else TARGET_ARGS="--target build"; fi
fi
# shellcheck disable=SC2086 # TARGET_ARGS is intentionally split
docker build -f "${DOCKERFILE}" ${TARGET_ARGS} --build-arg PESTO_CMAKE_ARGS="${PESTO_CMAKE_ARGS:-}" \
    --build-arg PESTO_BUILD_TARGETS="${PESTO_BUILD_TARGETS:-all}" -t "${PRIMARY_TAG}" .

# 3. Push the Primary Tag
docker push "${PRIMARY_TAG}"
log "Successfully pushed ${PRIMARY_TAG}"

# 4. Push 'latest' if conditions met
if [ "$PUSH_LATEST" = true ]; then
    log "Tagging and pushing 'latest' to ${LATEST_TAG}"
    docker tag "${PRIMARY_TAG}" "${LATEST_TAG}"
    docker push "${LATEST_TAG}"
    log "Successfully pushed ${LATEST_TAG}"
fi

echo "${PRIMARY_TAG}" >".gitlab-ci-docker-image"

log "Docker push workflow completed successfully."
