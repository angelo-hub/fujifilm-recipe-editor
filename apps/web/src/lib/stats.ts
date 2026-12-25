import type { RecipeStats } from '@fuji/share'

/** "★ 4.5 (12)", or null before the first review. */
export function ratingLabel(s: RecipeStats): string | null {
  return s.ratingAverage === null ? null : `★ ${s.ratingAverage.toFixed(1)} (${s.ratingCount})`
}

/** "In 30 libraries", or null when nobody has added it yet. */
export function libraryLabel(s: RecipeStats): string | null {
  if (s.libraryCount === 0) return null
  return `In ${s.libraryCount} ${s.libraryCount === 1 ? 'library' : 'libraries'}`
}
