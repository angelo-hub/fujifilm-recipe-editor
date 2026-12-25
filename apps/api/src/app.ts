import { Hono, type Context } from 'hono'
import { bodyLimit } from 'hono/body-limit'
import { cors } from 'hono/cors'
import { secureHeaders } from 'hono/secure-headers'
import { z } from 'zod'
import {
  DAILY_QUOTAS,
  DEVICE_KEY_HEADER,
  CAMERA_SYSTEMS,
  LIMITS,
  RECIPE_SORTS,
  deviceKeySchema,
  reviewRequestSchema,
  type QuotaKind,
  imageCompleteRequestSchema,
  imageUploadRequestSchema,
  publishRequestSchema,
  updateRequestSchema,
  type ImageUploadResponse,
  type PublishResponse,
} from '@fuji/share'
import {
  deviceHash,
  hashToken,
  newId,
  newManageToken,
  sameHash,
  signUpload,
  verifyUpload,
} from './ids.ts'
import { deleteNow, FINALIZE_GRACE_MS } from './cleanup.ts'
import { processImage } from './images.ts'
import { rateLimit } from './rateLimit.ts'
import { STAGING_PREFIX, UPLOAD_URL_TTL_SECONDS, type BlobStore } from './storage.ts'
import type { RecipeStore } from './store.ts'

export interface AppDeps {
  store: RecipeStore
  /** Null when the server runs without object storage: image routes answer 503. */
  blobs: BlobStore | null
  uploadSecret: string
  /** Keys device-key hashes (ids.ts deviceHash). */
  hashPepper: string
  adminToken?: string
  /** Shared with apps/web so it can pass visitors' addresses for rate limiting (rateLimit.ts). */
  proxySecret?: string
  corsOrigins?: string[]
  /** Write limit per client per window; tests raise it. */
  writeLimit?: { windowMs: number; max: number }
  /** Per-device daily limits; tests lower them. */
  quotas?: Record<QuotaKind, number>
  /** Today as YYYY-MM-DD (UTC); tests move it. */
  today?: () => string
}

const listQuerySchema = z.object({
  system: z.enum(CAMERA_SYSTEMS).optional(),
  /** A film simulation or base preset, e.g. `system=fujifilm&base=Classic Chrome`. */
  base: z.string().trim().max(40).optional(),
  tag: z.string().trim().max(LIMITS.tagMax).optional(),
  sort: z.enum(RECIPE_SORTS).default('new'),
  cursor: z.string().max(200).optional(),
  limit: z.coerce.number().int().min(1).max(50).default(24),
})

const reportSchema = z.strictObject({
  reason: z.string().trim().min(1).max(500),
  /** Report one review instead of the recipe. */
  reviewId: z.string().max(40).optional(),
})

const pageQuerySchema = z.object({
  cursor: z.string().max(200).optional(),
  limit: z.coerce.number().int().min(1).max(50).default(20),
})

function bearer(c: Context): string | null {
  const h = c.req.header('authorization')
  return h?.startsWith('Bearer ') ? h.slice(7).trim() : null
}

async function readJson<T extends z.ZodType>(c: Context, schema: T) {
  const body = await c.req.json().catch(() => undefined)
  return schema.safeParse(body)
}

/** The caller's anonymous device key, or null if it's missing or malformed. */
function deviceKey(c: Context): string | null {
  const key = deviceKeySchema.safeParse(c.req.header(DEVICE_KEY_HEADER))
  return key.success ? key.data : null
}
const needDevice = (c: Context) =>
  c.json({ error: `send the app's anonymous ${DEVICE_KEY_HEADER}` }, 400)

function invalid(c: Context, error: z.ZodError) {
  return c.json(
    {
      error: 'invalid request',
      issues: error.issues.map((i) => ({ path: i.path.join('.'), message: i.message })),
    },
    400,
  )
}

export function createApp(deps: AppDeps) {
  const { store, blobs } = deps
  const app = new Hono()
  const writes = rateLimit({
    ...(deps.writeLimit ?? { windowMs: 60 * 60 * 1000, max: 60 }),
    proxySecret: deps.proxySecret,
  })

  app.use(secureHeaders())
  app.use(
    '/v1/*',
    cors({
      origin: deps.corsOrigins ?? [],
      allowMethods: ['GET', 'POST', 'PUT', 'PATCH', 'DELETE'],
      allowHeaders: ['Content-Type', 'Authorization', DEVICE_KEY_HEADER],
      maxAge: 600,
    }),
  )
  app.use('/v1/*', bodyLimit({ maxSize: 64 * 1024 }))

  const adminHash = deps.adminToken ? hashToken(deps.adminToken) : null
  const isAdmin = (token: string | null) => !!(token && adminHash && sameHash(token, adminHash))

  /** The recipe's owner (manage token) or the operator (admin token). */
  async function authorize(c: Context, id: string): Promise<'owner' | 'admin' | null> {
    const token = bearer(c)
    if (!token) return null
    if (isAdmin(token)) return 'admin'
    const hash = await store.tokenHash(id)
    return hash && sameHash(token, hash) ? 'owner' : null
  }

  const quotas = deps.quotas ?? DAILY_QUOTAS
  const today = deps.today ?? (() => new Date().toISOString().slice(0, 10))

  /** The device key hashed for one recipe: what reviews and library adds are keyed on. */
  const forRecipe = (recipeId: string, key: string) =>
    deviceHash(deps.hashPepper, `recipe:${recipeId}`, key)

  /** Counts one `kind` for the device today; false once it is over the daily limit. */
  function consume(key: string, kind: QuotaKind) {
    const day = today()
    return store.consumeQuota(
      deviceHash(deps.hashPepper, `quota:${day}`, key),
      day,
      kind,
      quotas[kind],
    )
  }
  const overQuota = (c: Context, kind: QuotaKind) =>
    c.json({ error: `daily limit reached: ${quotas[kind]} ${kind} per device per day` }, 429)

  app.get('/health', (c) => c.json({ ok: true }))

  app.get('/v1/recipes', async (c) => {
    const q = listQuerySchema.safeParse(c.req.query())
    if (!q.success) return invalid(c, q.error)
    c.header('Cache-Control', 'public, max-age=30')
    return c.json(await store.list(q.data))
  })

  app.post('/v1/recipes', writes, async (c) => {
    const key = deviceKey(c)
    if (!key) return needDevice(c)
    const req = await readJson(c, publishRequestSchema)
    if (!req.success) return invalid(c, req.error)
    if (!(await consume(key, 'recipes'))) return overQuota(c, 'recipes')
    const manageToken = newManageToken()
    const recipe = await store.publish(req.data, manageToken, (id) => forRecipe(id, key))
    return c.json({ recipe, manageToken } satisfies PublishResponse, 201)
  })

  app.get('/v1/recipes/:id', async (c) => {
    const recipe = await store.get(c.req.param('id'))
    if (!recipe) return c.json({ error: 'not found' }, 404)
    c.header('Cache-Control', 'public, max-age=30')
    return c.json(recipe)
  })

  app.patch('/v1/recipes/:id', writes, async (c) => {
    const id = c.req.param('id')
    if ((await authorize(c, id)) !== 'owner') return c.json({ error: 'not found' }, 404)
    const req = await readJson(c, updateRequestSchema)
    if (!req.success) return invalid(c, req.error)
    return c.json(await store.update(id, req.data))
  })

  app.delete('/v1/recipes/:id', async (c) => {
    const id = c.req.param('id')
    if (!(await authorize(c, id))) return c.json({ error: 'not found' }, 404)
    const keys = await store.delete(id)
    await deleteNow(store, blobs, keys)
    return c.body(null, 204)
  })

  app.post('/v1/recipes/:id/report', writes, async (c) => {
    const id = c.req.param('id')
    const req = await readJson(c, reportSchema)
    if (!req.success) return invalid(c, req.error)
    if (!(await store.tokenHash(id))) return c.json({ error: 'not found' }, 404)
    const { reviewId } = req.data
    if (reviewId && !(await store.reviewBelongs(id, reviewId))) {
      return c.json({ error: 'no such review on this recipe' }, 404)
    }
    await store.report(id, req.data.reason, reviewId)
    return c.body(null, 202)
  })

  // Reviews: one per device per recipe; sending again replaces it.

  app.get('/v1/recipes/:id/reviews', async (c) => {
    const q = pageQuerySchema.safeParse(c.req.query())
    if (!q.success) return invalid(c, q.error)
    const id = c.req.param('id')
    if (!(await store.tokenHash(id))) return c.json({ error: 'not found' }, 404)
    c.header('Cache-Control', 'public, max-age=30')
    return c.json(await store.listReviews(id, q.data.cursor, q.data.limit))
  })

  app.put('/v1/recipes/:id/review', writes, async (c) => {
    const key = deviceKey(c)
    if (!key) return needDevice(c)
    const id = c.req.param('id')
    const req = await readJson(c, reviewRequestSchema)
    if (!req.success) return invalid(c, req.error)
    if (!(await store.tokenHash(id))) return c.json({ error: 'not found' }, 404)
    const hash = forRecipe(id, key)
    if (await store.isOwnerDevice(id, hash)) {
      return c.json({ error: "you can't review your own recipe" }, 403)
    }
    if (!(await consume(key, 'reviews'))) return overQuota(c, 'reviews')
    const saved = await store.upsertReview(id, hash, req.data)
    if (!saved) return c.json({ error: 'not found' }, 404)
    return c.json(saved.review, saved.created ? 201 : 200)
  })

  app.delete('/v1/recipes/:id/review', async (c) => {
    const key = deviceKey(c)
    if (!key) return needDevice(c)
    const id = c.req.param('id')
    const gone = await store.deleteReview(id, { reviewerHash: forRecipe(id, key) })
    return gone ? c.body(null, 204) : c.json({ error: 'not found' }, 404)
  })

  app.delete('/v1/recipes/:id/reviews/:reviewId', async (c) => {
    if (!isAdmin(bearer(c))) return c.json({ error: 'not found' }, 404)
    const gone = await store.deleteReview(c.req.param('id'), { reviewId: c.req.param('reviewId') })
    return gone ? c.body(null, 204) : c.json({ error: 'not found' }, 404)
  })

  // Library adds: the app calls this when someone adds a shared recipe to their
  // library, so the gallery can show what people actually use. Counted once per
  // device; the publisher's own device doesn't count.

  app.put('/v1/recipes/:id/library', writes, async (c) => {
    const key = deviceKey(c)
    if (!key) return needDevice(c)
    const id = c.req.param('id')
    if (!(await store.tokenHash(id))) return c.json({ error: 'not found' }, 404)
    const hash = forRecipe(id, key)
    if (!(await store.isOwnerDevice(id, hash))) await store.addToLibrary(id, hash)
    return c.body(null, 204)
  })

  app.delete('/v1/recipes/:id/library', async (c) => {
    const key = deviceKey(c)
    if (!key) return needDevice(c)
    const id = c.req.param('id')
    await store.removeFromLibrary(id, forRecipe(id, key))
    return c.body(null, 204)
  })

  // Images: 1. ask for an upload URL, 2. PUT the file to R2, 3. complete.

  app.post('/v1/recipes/:id/images', writes, async (c) => {
    if (!blobs) return c.json({ error: 'images are not enabled on this server' }, 503)
    const id = c.req.param('id')
    const device = deviceKey(c)
    if (!device) return needDevice(c)
    if ((await authorize(c, id)) !== 'owner') return c.json({ error: 'not found' }, 404)
    const req = await readJson(c, imageUploadRequestSchema)
    if (!req.success) return invalid(c, req.error)
    if ((await store.imageCount(id)) >= LIMITS.imagesPerRecipe) {
      return c.json({ error: `a recipe has at most ${LIMITS.imagesPerRecipe} images` }, 409)
    }
    // Counted when the upload URL is handed out, since that is what lets bytes into the bucket.
    if (!(await consume(device, 'images'))) return overQuota(c, 'images')
    const { contentType, size } = req.data
    const key = `${STAGING_PREFIX}${id}/${newId(16)}`
    const exp = Math.floor(Date.now() / 1000) + UPLOAD_URL_TTL_SECONDS
    const url = await blobs.presignPut(key, contentType, size, UPLOAD_URL_TTL_SECONDS)
    const answer: ImageUploadResponse = {
      url,
      headers: { 'Content-Type': contentType, 'Content-Length': String(size) },
      token: signUpload({ recipeId: id, key, size, contentType, exp }, deps.uploadSecret),
      expiresAt: new Date(exp * 1000).toISOString(),
    }
    return c.json(answer, 201)
  })

  app.post('/v1/recipes/:id/images/complete', writes, async (c) => {
    if (!blobs) return c.json({ error: 'images are not enabled on this server' }, 503)
    const id = c.req.param('id')
    if ((await authorize(c, id)) !== 'owner') return c.json({ error: 'not found' }, 404)
    const req = await readJson(c, imageCompleteRequestSchema)
    if (!req.success) return invalid(c, req.error)
    const claims = verifyUpload(req.data.token, deps.uploadSecret)
    if (!claims || claims.recipeId !== id)
      return c.json({ error: 'invalid or expired upload token' }, 400)
    if ((await store.imageCount(id)) >= LIMITS.imagesPerRecipe) {
      await blobs.delete([claims.key])
      return c.json({ error: `a recipe has at most ${LIMITS.imagesPerRecipe} images` }, 409)
    }
    const staged = await blobs.get(claims.key, claims.size)
    if (!staged) return c.json({ error: 'nothing was uploaded for this token' }, 409)
    let processed
    try {
      processed = await processImage(staged)
    } catch {
      await blobs.delete([claims.key])
      return c.json({ error: 'the upload is not an image this server can read' }, 422)
    }
    // Order matters for recovery. The public key is queued for deletion before
    // it is written, and the queue entry is cleared in the same transaction as
    // the image row. If anything fails in between, the janitor removes the
    // orphan after FINALIZE_GRACE_MS. The staged upload is kept until the row is
    // committed, so the phone can retry with the same token.
    const imageId = newId(12)
    const key = `images/${id}/${imageId}.webp`
    await store.reserveKey(key, FINALIZE_GRACE_MS)
    await blobs.put(key, processed.data, 'image/webp')
    const image = await store.addImage(
      {
        id: imageId,
        recipeId: id,
        key,
        width: processed.width,
        height: processed.height,
        caption: req.data.caption || null,
        subjects: [...new Set(req.data.subjects ?? [])],
      },
      LIMITS.imagesPerRecipe,
    )
    if (!image) {
      await deleteNow(store, blobs, [key])
      await blobs.delete([claims.key]).catch(() => {})
      return c.json({ error: `a recipe has at most ${LIMITS.imagesPerRecipe} images` }, 409)
    }
    // Staged uploads also expire through the tmp/ lifecycle rule, so a failure here is harmless.
    await blobs.delete([claims.key]).catch(() => {})
    return c.json(image, 201)
  })

  app.delete('/v1/recipes/:id/images/:imageId', async (c) => {
    const id = c.req.param('id')
    if (!(await authorize(c, id))) return c.json({ error: 'not found' }, 404)
    const key = await store.deleteImage(id, c.req.param('imageId'))
    if (!key) return c.json({ error: 'not found' }, 404)
    await deleteNow(store, blobs, [key])
    return c.body(null, 204)
  })

  app.get('/v1/admin/reports', async (c) => {
    if (!isAdmin(bearer(c))) return c.json({ error: 'not found' }, 404)
    return c.json(await store.listReports())
  })

  app.onError((err, c) => {
    console.error(err)
    return c.json({ error: 'internal error' }, 500)
  })

  return app
}
