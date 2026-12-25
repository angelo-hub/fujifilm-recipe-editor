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
  film?: string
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

export async function report(id: string, reason: string, reviewId?: string): Promise<boolean> {
  const res = await fetch(`${base()}/v1/recipes/${encodeURIComponent(id)}/report`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify({ reason, reviewId }),
  })
  return res.ok
}
