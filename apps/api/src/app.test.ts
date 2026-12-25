import { PGlite } from '@electric-sql/pglite'
import { drizzle } from 'drizzle-orm/pglite'
import { migrate } from 'drizzle-orm/pglite/migrator'
import sharp from 'sharp'
import { beforeEach, describe, expect, it } from 'vitest'
import { randomBytes } from 'node:crypto'
import type {
  ImageUploadResponse,
  ReviewPage,
  PublishResponse,
  RecipePage,
  SharedImage,
  SharedRecipe,
} from '@fuji/share'
import { createApp } from './app.ts'
import type { Db } from './db/client.ts'
import * as schema from './db/schema.ts'
import type { BlobStore } from './storage.ts'
import { RecipeStore } from './store.ts'

/** In-memory stand-in for R2: a presigned URL is just the key. */
class MemoryBlobs implements BlobStore {
  objects = new Map<string, { body: Buffer; contentType: string }>()
  async presignPut(key: string) {
    return `memory://${key}`
  }
  async get(key: string, maxBytes: number) {
    const o = this.objects.get(key)
    return o && o.body.length <= maxBytes ? o.body : null
  }
  async put(key: string, body: Buffer, contentType: string) {
    this.objects.set(key, { body, contentType })
  }
  async delete(keys: string[]) {
    for (const k of keys) this.objects.delete(k)
  }
  publicUrl(key: string) {
    return `https://img.test/${key}`
  }
  /** What the phone does with the presigned URL. */
  upload(url: string, body: Buffer, contentType: string) {
    this.objects.set(url.replace('memory://', ''), { body, contentType })
  }
}

const recipe = {
  name: 'Warm Chrome',
  film: 'Classic Chrome',
  grain: 'weak-small',
  wb: 'auto',
  wb_shift: [2, -4],
  highlight: -1,
  shadow: -1,
}

let blobs: MemoryBlobs
let app: ReturnType<typeof createApp>
let day = '2026-12-25'

const device = () => randomBytes(32).toString('base64url')
/** The publishing phone; other phones get their own key. */
const OWNER = device()

beforeEach(async () => {
  day = '2026-12-25'
  const client = new PGlite()
  const db = drizzle(client, { schema }) as unknown as Db
  await migrate(drizzle(client), {
    migrationsFolder: new URL('../drizzle', import.meta.url).pathname,
  })
  blobs = new MemoryBlobs()
  app = createApp({
    store: new RecipeStore(db, (k) => blobs.publicUrl(k)),
    blobs,
    uploadSecret: 'x'.repeat(32),
    hashPepper: 'p'.repeat(32),
    quotas: { recipes: 10, images: 8, reviews: 3 },
    today: () => day,
    adminToken: 'admin-secret',
    writeLimit: { windowMs: 60_000, max: 1000 },
  })
})

function call(method: string, path: string, body?: unknown, token?: string, deviceKey = OWNER) {
  const headers: Record<string, string> = { 'x-device-key': deviceKey }
  if (body !== undefined) headers['content-type'] = 'application/json'
  if (token) headers.authorization = `Bearer ${token}`
  return app.request(path, {
    method,
    headers,
    body: body === undefined ? undefined : JSON.stringify(body),
  })
}

async function publish(extra: object = {}): Promise<PublishResponse> {
  const res = await call('POST', '/v1/recipes', { recipe, tags: ['Golden Hour'], ...extra })
  expect(res.status).toBe(201)
  return (await res.json()) as PublishResponse
}

async function photo(): Promise<Buffer> {
  // A JPEG with EXIF (camera make, GPS-like comment) to check it's gone after processing.
  return sharp({ create: { width: 3000, height: 2000, channels: 3, background: '#c08040' } })
    .jpeg()
    .withExif({ IFD0: { Make: 'FUJIFILM', Model: 'X-M5', ImageDescription: 'home 51.5,-0.12' } })
    .toBuffer()
}

describe('recipes', () => {
  it('publishes anonymously and reads back', async () => {
    const { recipe: shared, manageToken } = await publish()
    expect(manageToken.length).toBeGreaterThan(30)
    expect(shared).toMatchObject({ title: 'Warm Chrome', author: null, tags: ['golden hour'] })
    const res = await call('GET', `/v1/recipes/${shared.id}`)
    expect(res.status).toBe(200)
    const got = (await res.json()) as SharedRecipe
    expect(got.recipe).toEqual(recipe)
    expect(JSON.stringify(got)).not.toContain(manageToken)
  })

  it('rejects an invalid recipe', async () => {
    const res = await call('POST', '/v1/recipes', { recipe: { ...recipe, film: 'Kodachrome' } })
    expect(res.status).toBe(400)
  })

  it('lists newest first, filters and pages', async () => {
    for (let i = 0; i < 5; i++) await publish({ title: `r${i}` })
    await publish({ title: 'mono', recipe: { name: 'Mono', film: 'Acros' }, tags: ['night'] })
    const first = (await (await call('GET', '/v1/recipes?limit=4')).json()) as RecipePage
    expect(first.recipes[0]?.title).toBe('mono')
    const second = (await (
      await call('GET', `/v1/recipes?limit=4&cursor=${first.nextCursor}`)
    ).json()) as RecipePage
    expect(second.nextCursor).toBeNull()
    // Recipes published in the same millisecond order by id; every one shows up exactly once.
    const titles = [...first.recipes, ...second.recipes].map((r) => r.title)
    expect(titles.toSorted()).toEqual(['mono', 'r0', 'r1', 'r2', 'r3', 'r4'])
    const times = [...first.recipes, ...second.recipes].map((r) => r.createdAt)
    expect(times).toEqual(times.toSorted().toReversed())
    const acros = (await (await call('GET', '/v1/recipes?film=Acros')).json()) as RecipePage
    expect(acros.recipes.map((r) => r.title)).toEqual(['mono'])
    const night = (await (await call('GET', '/v1/recipes?tag=night')).json()) as RecipePage
    expect(night.recipes).toHaveLength(1)
  })

  it('only the manage token edits and deletes', async () => {
    const { recipe: shared, manageToken } = await publish()
    expect((await call('PATCH', `/v1/recipes/${shared.id}`, { title: 'x' })).status).toBe(404)
    expect((await call('PATCH', `/v1/recipes/${shared.id}`, { title: 'x' }, 'wrong')).status).toBe(
      404,
    )
    const ok = await call('PATCH', `/v1/recipes/${shared.id}`, { title: 'Renamed' }, manageToken)
    expect(((await ok.json()) as SharedRecipe).title).toBe('Renamed')
    expect((await call('DELETE', `/v1/recipes/${shared.id}`, undefined, 'wrong')).status).toBe(404)
    expect((await call('DELETE', `/v1/recipes/${shared.id}`, undefined, manageToken)).status).toBe(
      204,
    )
    expect((await call('GET', `/v1/recipes/${shared.id}`)).status).toBe(404)
  })

  it('lets the admin take down a reported recipe', async () => {
    const { recipe: shared } = await publish()
    expect((await call('POST', `/v1/recipes/${shared.id}/report`, { reason: 'spam' })).status).toBe(
      202,
    )
    const reports = (await (
      await call('GET', '/v1/admin/reports', undefined, 'admin-secret')
    ).json()) as unknown[]
    expect(reports).toHaveLength(1)
    expect((await call('GET', '/v1/admin/reports', undefined, 'nope')).status).toBe(404)
    expect(
      (await call('DELETE', `/v1/recipes/${shared.id}`, undefined, 'admin-secret')).status,
    ).toBe(204)
  })
})

async function upload(id: string, token: string, body: Buffer, extra: object = {}) {
  const plan = await call(
    'POST',
    `/v1/recipes/${id}/images`,
    { contentType: 'image/jpeg', size: body.length },
    token,
  )
  expect(plan.status).toBe(201)
  const { url, headers, token: uploadToken } = (await plan.json()) as ImageUploadResponse
  expect(headers['Content-Length']).toBe(String(body.length))
  blobs.upload(url, body, 'image/jpeg')
  return call('POST', `/v1/recipes/${id}/images/complete`, { token: uploadToken, ...extra }, token)
}

describe('images', () => {
  it('stores a resized copy without metadata and drops the staged upload', async () => {
    const { recipe: shared, manageToken } = await publish()
    const res = await upload(shared.id, manageToken, await photo(), {
      caption: 'dusk',
      subjects: ['street'],
    })
    expect(res.status).toBe(201)
    const image = (await res.json()) as SharedImage
    expect(image).toMatchObject({
      width: 2048,
      height: 1365,
      caption: 'dusk',
      subjects: ['street'],
    })
    const keys = [...blobs.objects.keys()]
    expect(keys).toEqual([`images/${shared.id}/${image.id}.webp`])
    const stored = blobs.objects.get(keys[0]!)!
    expect(stored.contentType).toBe('image/webp')
    const meta = await sharp(stored.body).metadata()
    expect(meta.format).toBe('webp')
    expect(meta.exif).toBeUndefined()
    expect(stored.body.includes('FUJIFILM')).toBe(false)
    const got = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(got.images[0]?.url).toBe(`https://img.test/images/${shared.id}/${image.id}.webp`)
  })

  it('refuses a token from another recipe, bytes that are not an image, and too many images', async () => {
    const a = await publish()
    const b = await publish()
    const plan = await call(
      'POST',
      `/v1/recipes/${a.recipe.id}/images`,
      { contentType: 'image/jpeg', size: 10 },
      a.manageToken,
    )
    const { token } = (await plan.json()) as ImageUploadResponse
    const cross = await call(
      'POST',
      `/v1/recipes/${b.recipe.id}/images/complete`,
      { token },
      b.manageToken,
    )
    expect(cross.status).toBe(400)

    const junk = await upload(a.recipe.id, a.manageToken, Buffer.from('not an image'))
    expect(junk.status).toBe(422)
    expect(blobs.objects.size).toBe(0)

    const small = await sharp({
      create: { width: 10, height: 10, channels: 3, background: '#000' },
    })
      .jpeg()
      .toBuffer()
    for (let i = 0; i < 6; i++)
      expect((await upload(a.recipe.id, a.manageToken, small)).status).toBe(201)
    const seventh = await call(
      'POST',
      `/v1/recipes/${a.recipe.id}/images`,
      { contentType: 'image/jpeg', size: 10 },
      a.manageToken,
    )
    expect(seventh.status).toBe(409)
  })

  it('removes image objects when the recipe is deleted', async () => {
    const { recipe: shared, manageToken } = await publish()
    await upload(shared.id, manageToken, await photo())
    expect(blobs.objects.size).toBe(1)
    await call('DELETE', `/v1/recipes/${shared.id}`, undefined, manageToken)
    expect(blobs.objects.size).toBe(0)
  })
})

const plan = (id: string, token: string) =>
  call('POST', `/v1/recipes/${id}/images`, { contentType: 'image/jpeg', size: 10 }, token)

describe('per-device limits', () => {
  it('needs a device key to publish', async () => {
    const res = await app.request('/v1/recipes', {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ recipe }),
    })
    expect(res.status).toBe(400)
  })

  it('caps recipes per device per day, and resets the next day', async () => {
    for (let i = 0; i < 10; i++) await publish()
    expect((await call('POST', '/v1/recipes', { recipe })).status).toBe(429)
    // Another phone is unaffected.
    expect((await call('POST', '/v1/recipes', { recipe }, undefined, device())).status).toBe(201)
    day = '2026-12-26'
    expect((await call('POST', '/v1/recipes', { recipe })).status).toBe(201)
  })

  it('caps image uploads per device per day across recipes', async () => {
    const a = await publish()
    const b = await publish()
    for (let i = 0; i < 5; i++) expect((await plan(a.recipe.id, a.manageToken)).status).toBe(201)
    for (let i = 0; i < 3; i++) expect((await plan(b.recipe.id, b.manageToken)).status).toBe(201)
    expect((await plan(b.recipe.id, b.manageToken)).status).toBe(429)
  })
})

describe('reviews', () => {
  it('keeps one review per device, replaces it, and averages ratings', async () => {
    const { recipe: shared } = await publish()
    const alice = device()
    const bob = device()
    const first = await call(
      'PUT',
      `/v1/recipes/${shared.id}/review`,
      { rating: 2 },
      undefined,
      alice,
    )
    expect(first.status).toBe(201)
    const again = await call(
      'PUT',
      `/v1/recipes/${shared.id}/review`,
      { rating: 4, body: 'Lovely in shade', author: 'Al' },
      undefined,
      alice,
    )
    expect(again.status).toBe(200)
    await call('PUT', `/v1/recipes/${shared.id}/review`, { rating: 5 }, undefined, bob)

    const got = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(got.stats).toEqual({ ratingAverage: 4.5, ratingCount: 2, libraryCount: 0 })
    const page = (await (
      await call('GET', `/v1/recipes/${shared.id}/reviews`)
    ).json()) as ReviewPage
    expect(page.reviews).toHaveLength(2)
    expect(page.reviews.find((r) => r.author === 'Al')).toMatchObject({
      rating: 4,
      body: 'Lovely in shade',
    })
    expect(JSON.stringify(page)).not.toContain(alice)

    expect(
      (await call('DELETE', `/v1/recipes/${shared.id}/review`, undefined, undefined, alice)).status,
    ).toBe(204)
    const after = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(after.stats).toMatchObject({ ratingAverage: 5, ratingCount: 1 })
  })

  it('stops the publisher rating their own recipe', async () => {
    const { recipe: shared } = await publish()
    const res = await call('PUT', `/v1/recipes/${shared.id}/review`, { rating: 5 })
    expect(res.status).toBe(403)
  })

  it('validates the rating and caps reviews per day', async () => {
    const { recipe: shared } = await publish()
    const r = device()
    expect(
      (await call('PUT', `/v1/recipes/${shared.id}/review`, { rating: 6 }, undefined, r)).status,
    ).toBe(400)
    for (let i = 0; i < 3; i++) {
      expect(
        (await call('PUT', `/v1/recipes/${shared.id}/review`, { rating: 3 }, undefined, r)).status,
      ).toBeLessThan(300)
    }
    expect(
      (await call('PUT', `/v1/recipes/${shared.id}/review`, { rating: 3 }, undefined, r)).status,
    ).toBe(429)
  })

  it('lets the admin remove a reported review', async () => {
    const { recipe: shared } = await publish()
    const res = await call(
      'PUT',
      `/v1/recipes/${shared.id}/review`,
      { rating: 1, body: 'spam' },
      undefined,
      device(),
    )
    const { id } = (await res.json()) as { id: string }
    expect(
      (await call('POST', `/v1/recipes/${shared.id}/report`, { reason: 'spam', reviewId: id }))
        .status,
    ).toBe(202)
    expect(
      (await call('DELETE', `/v1/recipes/${shared.id}/reviews/${id}`, undefined, 'nope')).status,
    ).toBe(404)
    expect(
      (await call('DELETE', `/v1/recipes/${shared.id}/reviews/${id}`, undefined, 'admin-secret'))
        .status,
    ).toBe(204)
    const got = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(got.stats.ratingCount).toBe(0)
  })
})

describe('library adds and sorting', () => {
  it('counts each device once and ignores the publisher', async () => {
    const { recipe: shared } = await publish()
    const phone = device()
    await call('PUT', `/v1/recipes/${shared.id}/library`, undefined, undefined, phone)
    await call('PUT', `/v1/recipes/${shared.id}/library`, undefined, undefined, phone)
    await call('PUT', `/v1/recipes/${shared.id}/library`, undefined, undefined, device())
    await call('PUT', `/v1/recipes/${shared.id}/library`)
    let got = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(got.stats.libraryCount).toBe(2)
    await call('DELETE', `/v1/recipes/${shared.id}/library`, undefined, undefined, phone)
    got = (await (await call('GET', `/v1/recipes/${shared.id}`)).json()) as SharedRecipe
    expect(got.stats.libraryCount).toBe(1)
  })

  it('sorts by popularity and by a rating that needs more than one review', async () => {
    const a = (await publish({ title: 'a' })).recipe.id
    const b = (await publish({ title: 'b' })).recipe.id
    const c = (await publish({ title: 'c' })).recipe.id
    for (let i = 0; i < 3; i++)
      await call('PUT', `/v1/recipes/${b}/library`, undefined, undefined, device())
    await call('PUT', `/v1/recipes/${c}/library`, undefined, undefined, device())
    // a: one 5-star review. c: four 4-star reviews, which should rank higher.
    await call('PUT', `/v1/recipes/${a}/review`, { rating: 5 }, undefined, device())
    for (let i = 0; i < 4; i++)
      await call('PUT', `/v1/recipes/${c}/review`, { rating: 4 }, undefined, device())

    const titles = async (q: string) =>
      ((await (await call('GET', `/v1/recipes?${q}`)).json()) as RecipePage).recipes.map(
        (r) => r.title,
      )
    expect(await titles('sort=popular')).toEqual(['b', 'c', 'a'])
    expect((await titles('sort=top'))[0]).toBe('c')

    // Paging through a sorted list returns every recipe once.
    const first = (await (
      await call('GET', '/v1/recipes?sort=popular&limit=2')
    ).json()) as RecipePage
    const second = (await (
      await call('GET', `/v1/recipes?sort=popular&limit=2&cursor=${first.nextCursor}`)
    ).json()) as RecipePage
    expect([...first.recipes, ...second.recipes].map((r) => r.title)).toEqual(['b', 'c', 'a'])
  })
})
