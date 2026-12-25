import type { APIRoute } from 'astro'
import { report } from '../../../lib/api'

// The report form posts here, and we pass it on to the API from the server, so
// the page needs no JavaScript and the browser never calls the API itself.
export const POST: APIRoute = async ({ params, request, redirect }) => {
  const id = params.id ?? ''
  const form = await request.formData()
  const reason = String(form.get('reason') ?? '')
    .trim()
    .slice(0, 500)
  const reviewId = String(form.get('reviewId') ?? '') || undefined
  if (reason) await report(id, reason, reviewId)
  return redirect(`/r/${encodeURIComponent(id)}?reported`, 303)
}
