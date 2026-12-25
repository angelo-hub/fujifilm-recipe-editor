import { createHash, randomBytes, timingSafeEqual } from 'node:crypto'
import type { Context, MiddlewareHandler } from 'hono'

/**
 * Fixed-window limit on writes, kept in memory only. The client address is
 * hashed with a salt that changes on every restart and never stored or logged,
 * so it can't be used to follow anyone around. With more than one replica each
 * one counts on its own, which is fine for this scale.
 */
export function rateLimit(opts: {
  windowMs: number
  max: number
  /** See clientAddress. */
  proxySecret?: string
}): MiddlewareHandler {
  const salt = randomBytes(16)
  const hits = new Map<string, { count: number; resetAt: number }>()
  let sweepAt = 0

  return async (c, next) => {
    const now = Date.now()
    if (now > sweepAt) {
      for (const [k, v] of hits) if (v.resetAt <= now) hits.delete(k)
      sweepAt = now + opts.windowMs
    }
    const addr = clientAddress(c, opts.proxySecret)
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

/**
 * Who to count a request against. Requests the gallery forwards for its
 * visitors (reports) all come from the gallery server, so it passes the
 * visitor's address in X-Client-Address, together with the shared
 * X-Proxy-Secret. That header is only trusted when the secret matches.
 * Otherwise the first X-Forwarded-For entry is used, which Railway's edge sets
 * to the connecting client.
 */
export function clientAddress(c: Context, proxySecret?: string): string {
  const forwarded = c.req.header('x-client-address')
  const secret = c.req.header('x-proxy-secret')
  if (forwarded && proxySecret && secret) {
    const a = Buffer.from(secret)
    const b = Buffer.from(proxySecret)
    if (a.length === b.length && timingSafeEqual(a, b)) return `via-site:${forwarded}`
  }
  return c.req.header('x-forwarded-for')?.split(',')[0]?.trim() || 'unknown'
}
