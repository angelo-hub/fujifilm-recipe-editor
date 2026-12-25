import type { BlobStore } from './storage.ts'
import type { RecipeStore } from './store.ts'

// The janitor: deletes bucket objects queued in pending_deletions (images of
// deleted recipes, and public copies whose database row never committed), and
// old upload counts. It runs at start-up and then on an interval (index.ts), so
// cleanup survives failed requests and restarts. Everything it does is
// idempotent, so running it on several replicas at once is safe.

export const SWEEP_INTERVAL_MS = 10 * 60 * 1000
/** How long a public copy may wait for its database row before it counts as orphaned. */
export const FINALIZE_GRACE_MS = 30 * 60 * 1000

export async function sweep(
  store: RecipeStore,
  blobs: BlobStore | null,
  today: string,
): Promise<void> {
  await store.deleteOldQuota(today)
  if (!blobs) return
  for (;;) {
    const keys = await store.dueDeletions(500)
    if (keys.length === 0) return
    await blobs.delete(keys)
    await store.finishDeletions(keys)
    if (keys.length < 500) return
  }
}

/**
 * Deletes keys right away and marks them done. On failure they stay queued
 * for the next sweep, so the caller can answer success either way.
 */
export async function deleteNow(
  store: RecipeStore,
  blobs: BlobStore | null,
  keys: string[],
): Promise<void> {
  if (!blobs || keys.length === 0) return
  try {
    await blobs.delete(keys)
    await store.finishDeletions(keys)
  } catch (err) {
    console.error('bucket delete failed; the janitor will retry', err)
  }
}
