import type { APIRoute } from 'astro'
import { report } from '../../../lib/api'

// The report form posts here, and we pass it on to the API from the server, so
// the page needs no JavaScript and the browser never calls the API itself. The
// visitor's address goes along (lib/api.ts) so the API rate-limits each visitor
// rather than the whole site.
export const POST: APIRoute = async ({ params, request, redirect, clientAddress }) => {
  const id = encodeURIComponent(params.id ?? '')
  const form = await request.formData()
  const reason = String(form.get('reason') ?? '')
    .trim()
    .slice(0, 500)
  if (!reason) return redirect(`/r/${id}?report=empty#report`, 303)
  const reviewId = String(form.get('reviewId') ?? '') || undefined
  // Railway's edge puts the visitor first in X-Forwarded-For; locally there is no proxy.
  const visitor = request.headers.get('x-forwarded-for')?.split(',')[0]?.trim() || clientAddress
  const result = await report(id, reason, { reviewId, visitor }).catch(() => 'failed' as const)
  return redirect(`/r/${id}?report=${result}#report`, 303)
}
