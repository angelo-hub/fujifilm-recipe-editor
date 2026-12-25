#!/usr/bin/env bash
# Makes the recipe-images bucket expire staged uploads under tmp/ after one day
# (uploads a phone started but never completed, apps/api/src/storage.ts) and
# abort incomplete multipart uploads. Run it once per bucket; running it again
# changes nothing. Other rules on the bucket are kept: R2's PUT replaces the
# whole lifecycle configuration, so the script reads it, swaps in our rule by
# ID and writes it back. Adapted from CollabSync's script of the same name.
#
# Env: AWS_ACCESS_KEY_ID, AWS_SECRET_ACCESS_KEY (an R2 API token with Admin Read
# & Write on the bucket; object-only tokens can't change lifecycle rules),
# R2_ENDPOINT (https://<account>.r2.cloudflarestorage.com), R2_BUCKET.
# Needs aws (CLI v2) and jq. Pass --dry-run to print the configuration instead.
set -euo pipefail

for var in AWS_ACCESS_KEY_ID AWS_SECRET_ACCESS_KEY R2_ENDPOINT R2_BUCKET; do
  if [ -z "${!var:-}" ]; then
    echo "error: $var is not set" >&2
    exit 1
  fi
done

# R2 rejects the default CRC checksum headers newer aws CLIs send on every request.
export AWS_REQUEST_CHECKSUM_CALCULATION=when_required
export AWS_RESPONSE_CHECKSUM_VALIDATION=when_required
export AWS_DEFAULT_REGION=auto
s3api() { aws s3api --endpoint-url "$R2_ENDPOINT" "$@"; }

RULE_ID=fuji-recipes-expire-tmp
rule=$(jq -n --arg id "$RULE_ID" '{
  ID: $id,
  Status: "Enabled",
  Filter: { Prefix: "tmp/" },
  Expiration: { Days: 1 },
  AbortIncompleteMultipartUpload: { DaysAfterInitiation: 1 }
}')

# Only a bucket with no lifecycle configuration yet starts from an empty list. Any other read
# failure (permissions, network) stops here, so rules we couldn't read are never overwritten.
err=$(mktemp)
trap 'rm -f "$err"' EXIT
if ! current=$(s3api get-bucket-lifecycle-configuration --bucket "$R2_BUCKET" 2>"$err"); then
  if grep -q NoSuchLifecycleConfiguration "$err"; then
    current='{"Rules":[]}'
  else
    cat "$err" >&2
    echo "error: could not read the lifecycle configuration of $R2_BUCKET; nothing was changed" >&2
    exit 1
  fi
fi
config=$(jq --argjson rule "$rule" --arg id "$RULE_ID" \
  '{ Rules: ([.Rules[]? | select(.ID != $id)] + [$rule]) }' <<<"$current")

if [ "${1:-}" = "--dry-run" ]; then
  echo "$config"
  exit 0
fi

s3api put-bucket-lifecycle-configuration --bucket "$R2_BUCKET" --lifecycle-configuration "$config"
echo "Lifecycle rules on $R2_BUCKET:"
s3api get-bucket-lifecycle-configuration --bucket "$R2_BUCKET" | jq -c '.Rules[] | {ID, Filter, Expiration}'
