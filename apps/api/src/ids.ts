import { createHash, createHmac, randomBytes, timingSafeEqual } from 'node:crypto'

const ALPHABET = '0123456789abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ'

/** A short random id for URLs (about 58 bits for the default length). */
export function newId(length = 10): string {
  const bytes = randomBytes(length)
  let out = ''
  for (const b of bytes) out += ALPHABET[b % ALPHABET.length]
  return out
}

/** The secret a phone keeps to edit or delete what it published. */
export function newManageToken(): string {
  return randomBytes(32).toString('base64url')
}

export function hashToken(token: string): string {
  return createHash('sha256').update(token).digest('hex')
}

export function sameHash(token: string, hash: string): boolean {
  const a = Buffer.from(hashToken(token), 'hex')
  const b = Buffer.from(hash, 'hex')
  return a.length === b.length && timingSafeEqual(a, b)
}

// Upload tokens bind a staged object to one recipe, size and type, so the
// complete call can't promote somebody else's upload or a bigger file.

export interface UploadClaims {
  recipeId: string
  key: string
  size: number
  contentType: string
  /** Expiry, seconds since the epoch. */
  exp: number
}

export function signUpload(claims: UploadClaims, secret: string): string {
  const body = Buffer.from(JSON.stringify(claims)).toString('base64url')
  const mac = createHmac('sha256', secret).update(body).digest('base64url')
  return `${body}.${mac}`
}

export function verifyUpload(token: string, secret: string, now = Date.now()): UploadClaims | null {
  const [body, mac] = token.split('.')
  if (!body || !mac) return null
  const expected = createHmac('sha256', secret).update(body).digest()
  const given = Buffer.from(mac, 'base64url')
  if (given.length !== expected.length || !timingSafeEqual(given, expected)) return null
  try {
    const claims = JSON.parse(Buffer.from(body, 'base64url').toString()) as UploadClaims
    return claims.exp * 1000 > now ? claims : null
  } catch {
    return null
  }
}

/**
 * A device key hashed for one scope (a recipe, or a day of upload counting),
 * keyed with the server's pepper. Without the pepper a database copy can't be
 * checked against a guessed key, and different scopes give unrelated hashes, so
 * rows can't be joined up into one device's history.
 */
export function deviceHash(pepper: string, scope: string, deviceKey: string): string {
  return createHmac('sha256', pepper).update(scope).update('\0').update(deviceKey).digest('hex')
}
