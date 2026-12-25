import { createHash, randomBytes } from 'node:crypto'
import type { MiddlewareHandler } from 'hono'

/**
 * Fixed-window limit on writes, kept in memory only. The client address is
 * hashed with a salt that changes on every restart and never stored or logged,
 * so it can't be used to follow anyone around. With more than one replica each
 * one counts on its own, which is fine for this scale.
 */
export function rateLimit(opts: { windowMs: number; max: number }): MiddlewareHandler {
  const salt = randomBytes(16)
  const hits = new Map<string, { count: number; resetAt: number }>()
  let sweepAt = 0

  return async (c, next) => {
    const now = Date.now()
    if (now > sweepAt) {
      for (const [k, v] of hits) if (v.resetAt <= now) hits.delete(k)
      sweepAt = now + opts.windowMs
    }
    // Railway's proxy puts the client first in X-Forwarded-For.
    const addr = c.req.header('x-forwarded-for')?.split(',')[0]?.trim() || 'unknown'
    const key = createHash('sha256').update(salt).update(addr).digest('base64url').slice(0, 16)
    const entry = hits.get(key)
    if (!entry || entry.resetAt <= now) {
      hits.set(key, { count: 1, resetAt: now + opts.windowMs })
    } else if (++entry.count > opts.max) {
      c.header('Retry-After', String(Math.ceil((entry.resetAt - now) / 1000)))
      return c.json({ error: 'too many requests' }, 429)
    }
    return next()
  }
}
