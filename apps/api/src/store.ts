import { and, arrayContains, asc, count, desc, eq, inArray, lt, or, sql } from 'drizzle-orm'
import type {
  ImageSubject,
  PublishRequest,
  SharedImage,
  SharedRecipe,
  UpdateRequest,
} from '@fuji/share'
import type { Db } from './db/client.ts'
import { images, recipes, reports } from './db/schema.ts'
import { hashToken, newId } from './ids.ts'

type RecipeRow = typeof recipes.$inferSelect
type ImageRow = typeof images.$inferSelect

export interface ListQuery {
  film?: string
  tag?: string
  cursor?: string
  limit: number
}

/** Database access for shared recipes. `publicUrl` turns an image key into its address. */
export class RecipeStore {
  private readonly db: Db
  private readonly publicUrl: (key: string) => string

  constructor(db: Db, publicUrl: (key: string) => string) {
    this.db = db
    this.publicUrl = publicUrl
  }

  private toImage(row: ImageRow): SharedImage {
    return {
      id: row.id,
      url: this.publicUrl(row.key),
      width: row.width,
      height: row.height,
      caption: row.caption,
      subjects: row.subjects as ImageSubject[],
    }
  }

  private toShared(row: RecipeRow, rowImages: ImageRow[]): SharedRecipe {
    return {
      id: row.id,
      title: row.title,
      description: row.description,
      author: row.author,
      tags: row.tags,
      camera: row.camera,
      recipe: row.recipe,
      images: rowImages.map((i) => this.toImage(i)),
      createdAt: row.createdAt.toISOString(),
      updatedAt: row.updatedAt.toISOString(),
    }
  }

  private async imagesFor(ids: string[]): Promise<Map<string, ImageRow[]>> {
    const byRecipe = new Map<string, ImageRow[]>()
    if (ids.length === 0) return byRecipe
    const rows = await this.db
      .select()
      .from(images)
      .where(inArray(images.recipeId, ids))
      .orderBy(asc(images.position))
    for (const r of rows) byRecipe.set(r.recipeId, [...(byRecipe.get(r.recipeId) ?? []), r])
    return byRecipe
  }

  async publish(req: PublishRequest, manageToken: string): Promise<SharedRecipe> {
    const [row] = await this.db
      .insert(recipes)
      .values({
        id: newId(),
        title: req.title ?? req.recipe.name,
        description: req.description ?? null,
        author: req.author ?? null,
        tags: [...new Set(req.tags ?? [])],
        camera: req.camera ?? null,
        film: req.recipe.film,
        recipe: req.recipe,
        manageTokenHash: hashToken(manageToken),
        // Set here, not by now(), so it has the millisecond precision the page cursor carries.
        createdAt: new Date(),
      })
      .returning()
    return this.toShared(row!, [])
  }

  async get(id: string): Promise<SharedRecipe | null> {
    const [row] = await this.db.select().from(recipes).where(eq(recipes.id, id))
    if (!row) return null
    return this.toShared(row, (await this.imagesFor([id])).get(id) ?? [])
  }

  /** The stored token hash, for the owner check. */
  async tokenHash(id: string): Promise<string | null> {
    const [row] = await this.db
      .select({ hash: recipes.manageTokenHash })
      .from(recipes)
      .where(eq(recipes.id, id))
    return row?.hash ?? null
  }

  /** Newest first. The cursor is the last item's `createdAt|id`. */
  async list(q: ListQuery): Promise<{ recipes: SharedRecipe[]; nextCursor: string | null }> {
    const where = []
    if (q.film) where.push(eq(recipes.film, q.film))
    if (q.tag) where.push(arrayContains(recipes.tags, [q.tag.toLowerCase()]))
    const after = q.cursor ? decodeCursor(q.cursor) : null
    if (after) {
      where.push(
        or(
          lt(recipes.createdAt, after.createdAt),
          and(eq(recipes.createdAt, after.createdAt), lt(recipes.id, after.id)),
        )!,
      )
    }
    const rows = await this.db
      .select()
      .from(recipes)
      .where(and(...where))
      .orderBy(desc(recipes.createdAt), desc(recipes.id))
      .limit(q.limit + 1)
    const page = rows.slice(0, q.limit)
    const byRecipe = await this.imagesFor(page.map((r) => r.id))
    const last = page.at(-1)
    return {
      recipes: page.map((r) => this.toShared(r, byRecipe.get(r.id) ?? [])),
      nextCursor: rows.length > q.limit && last ? encodeCursor(last) : null,
    }
  }

  async update(id: string, req: UpdateRequest): Promise<SharedRecipe | null> {
    const set: Partial<typeof recipes.$inferInsert> = { updatedAt: new Date() }
    if (req.recipe) {
      set.recipe = req.recipe
      set.film = req.recipe.film
    }
    if (req.title !== undefined) set.title = req.title
    if (req.description !== undefined) set.description = req.description || null
    if (req.author !== undefined) set.author = req.author
    if (req.tags !== undefined) set.tags = [...new Set(req.tags)]
    if (req.camera !== undefined) set.camera = req.camera
    await this.db.update(recipes).set(set).where(eq(recipes.id, id))
    return this.get(id)
  }

  /** Deletes the recipe (its images and reports go with it) and returns the image keys to remove. */
  async delete(id: string): Promise<string[]> {
    const keys = await this.db
      .select({ key: images.key })
      .from(images)
      .where(eq(images.recipeId, id))
    await this.db.delete(recipes).where(eq(recipes.id, id))
    return keys.map((k) => k.key)
  }

  async imageCount(recipeId: string): Promise<number> {
    const [row] = await this.db
      .select({ n: count() })
      .from(images)
      .where(eq(images.recipeId, recipeId))
    return row?.n ?? 0
  }

  async addImage(image: Omit<ImageRow, 'createdAt' | 'position'>): Promise<SharedImage> {
    const [row] = await this.db
      .insert(images)
      .values({
        ...image,
        position: sql`(select coalesce(max(${images.position}), -1) + 1 from ${images} where ${images.recipeId} = ${image.recipeId})`,
      })
      .returning()
    await this.db
      .update(recipes)
      .set({ updatedAt: new Date() })
      .where(eq(recipes.id, image.recipeId))
    return this.toImage(row!)
  }

  /** Removes one image and returns its key, or null if the recipe has no such image. */
  async deleteImage(recipeId: string, imageId: string): Promise<string | null> {
    const [row] = await this.db
      .delete(images)
      .where(and(eq(images.id, imageId), eq(images.recipeId, recipeId)))
      .returning({ key: images.key })
    return row?.key ?? null
  }

  async report(recipeId: string, reason: string): Promise<void> {
    await this.db.insert(reports).values({ id: newId(12), recipeId, reason })
  }

  async listReports(limit = 100) {
    return this.db.select().from(reports).orderBy(desc(reports.createdAt)).limit(limit)
  }
}

function encodeCursor(row: RecipeRow): string {
  return Buffer.from(`${row.createdAt.toISOString()}|${row.id}`).toString('base64url')
}

function decodeCursor(cursor: string): { createdAt: Date; id: string } | null {
  const [at, id] = Buffer.from(cursor, 'base64url').toString().split('|')
  const createdAt = new Date(at ?? '')
  return id && !Number.isNaN(createdAt.getTime()) ? { createdAt, id } : null
}
