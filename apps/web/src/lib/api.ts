import type { RecipePage, RecipeSort, ReviewPage, SharedRecipe } from '@fuji/share'

// The API is reached server-side only. On Railway this is the private address
// (http://api.railway.internal:3000); the browser never talks to it.
const base = () => (process.env.API_URL ?? 'http://localhost:3000').replace(/\/+$/, '')

async function get<T>(path: string): Promise<T | null> {
  const res = await fetch(`${base()}${path}`, { headers: { accept: 'application/json' } })
  if (res.status === 404) return null
  if (!res.ok) throw new Error(`api ${path}: ${res.status}`)
  return (await res.json()) as T
}

export function listRecipes(params: {
  system?: string
  base?: string
  tag?: string
  sort?: RecipeSort
  cursor?: string
}) {
  const q = new URLSearchParams()
  for (const [k, v] of Object.entries(params)) if (v) q.set(k, v)
  return get<RecipePage>(`/v1/recipes?${q}`)
}

export const getRecipe = (id: string) => get<SharedRecipe>(`/v1/recipes/${encodeURIComponent(id)}`)

export function listReviews(id: string, cursor?: string) {
  const q = cursor ? `?cursor=${encodeURIComponent(cursor)}` : ''
  return get<ReviewPage>(`/v1/recipes/${encodeURIComponent(id)}/reviews${q}`)
}

export type ReportResult = 'sent' | 'limited' | 'failed'

/**
 * Passes a visitor's report to the API. With API_PROXY_SECRET set (the API's
 * PROXY_SECRET), the visitor's address goes along so the API's rate limit counts
 * each visitor, not this server as a whole.
 */
export async function report(
  id: string,
  reason: string,
  opts: { reviewId?: string; visitor?: string } = {},
): Promise<ReportResult> {
  const headers: Record<string, string> = { 'content-type': 'application/json' }
  const secret = process.env.API_PROXY_SECRET
  if (secret && opts.visitor) {
    headers['x-proxy-secret'] = secret
    headers['x-client-address'] = opts.visitor
  }
  const res = await fetch(`${base()}/v1/recipes/${encodeURIComponent(id)}/report`, {
    method: 'POST',
    headers,
    body: JSON.stringify({ reason, reviewId: opts.reviewId }),
  })
  if (res.ok) return 'sent'
  return res.status === 429 ? 'limited' : 'failed'
}
