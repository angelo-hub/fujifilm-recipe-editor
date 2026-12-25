import { relations } from 'drizzle-orm'
import {
  date,
  index,
  integer,
  jsonb,
  pgTable,
  primaryKey,
  text,
  timestamp,
  uniqueIndex,
} from 'drizzle-orm/pg-core'
import type { Recipe } from '@fuji/share'

// Only what the author chose to publish is stored. There is no user table:
// a recipe is owned by whoever holds its manage token, whose SHA-256 is kept
// here. Requests are never tied to an IP address or account. Device keys
// (see packages/share) are only stored as keyed hashes scoped to one recipe or
// one day, so no column links a device's activity across recipes.

export const recipes = pgTable(
  'recipes',
  {
    id: text('id').primaryKey(),
    title: text('title').notNull(),
    description: text('description'),
    author: text('author'),
    tags: text('tags').array().notNull().default([]),
    camera: text('camera'),
    film: text('film').notNull(),
    recipe: jsonb('recipe').$type<Recipe>().notNull(),
    manageTokenHash: text('manage_token_hash').notNull(),
    /** The publishing device, hashed for this recipe only: its reviews and adds don't count. */
    ownerDeviceHash: text('owner_device_hash'),
    // Kept in step with reviews and library_adds (store.ts refreshStats), so lists sort on them.
    ratingCount: integer('rating_count').notNull().default(0),
    ratingSum: integer('rating_sum').notNull().default(0),
    /** Bayesian average × 1000 (store.ts), so a single 5-star review doesn't top the list. */
    ratingScore: integer('rating_score').notNull().default(0),
    libraryCount: integer('library_count').notNull().default(0),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => [
    index('recipes_created_idx').on(t.createdAt, t.id),
    index('recipes_film_idx').on(t.film),
    index('recipes_popular_idx').on(t.libraryCount, t.id),
    index('recipes_top_idx').on(t.ratingScore, t.id),
  ],
)

export const images = pgTable(
  'images',
  {
    id: text('id').primaryKey(),
    recipeId: text('recipe_id')
      .notNull()
      .references(() => recipes.id, { onDelete: 'cascade' }),
    /** Object key in the bucket. */
    key: text('key').notNull(),
    width: integer('width').notNull(),
    height: integer('height').notNull(),
    caption: text('caption'),
    subjects: text('subjects').array().notNull().default([]),
    position: integer('position').notNull(),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => [index('images_recipe_idx').on(t.recipeId, t.position)],
)

/** One review per device per recipe. `reviewerHash` is scoped to the recipe (ids.ts). */
export const reviews = pgTable(
  'reviews',
  {
    id: text('id').primaryKey(),
    recipeId: text('recipe_id')
      .notNull()
      .references(() => recipes.id, { onDelete: 'cascade' }),
    reviewerHash: text('reviewer_hash').notNull(),
    rating: integer('rating').notNull(),
    body: text('body'),
    author: text('author'),
    createdAt: timestamp('created_at', { withTimezone: true }).notNull(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull(),
  },
  (t) => [
    uniqueIndex('reviews_recipe_reviewer_idx').on(t.recipeId, t.reviewerHash),
    index('reviews_recipe_created_idx').on(t.recipeId, t.createdAt, t.id),
  ],
)

/** "Added to my library" from a share, once per device per recipe. No timestamp is kept. */
export const libraryAdds = pgTable(
  'library_adds',
  {
    recipeId: text('recipe_id')
      .notNull()
      .references(() => recipes.id, { onDelete: 'cascade' }),
    adderHash: text('adder_hash').notNull(),
  },
  (t) => [primaryKey({ columns: [t.recipeId, t.adderHash] })],
)

/** Per-device daily upload counts. The hash is scoped to the day, and old days are deleted. */
export const quotaUsage = pgTable(
  'quota_usage',
  {
    subjectHash: text('subject_hash').notNull(),
    day: date('day').notNull(),
    kind: text('kind').notNull(),
    count: integer('count').notNull(),
  },
  (t) => [primaryKey({ columns: [t.subjectHash, t.day, t.kind] })],
)

/** Reports from the site's "report" link. Nothing about the reporter is kept. */
export const reports = pgTable('reports', {
  id: text('id').primaryKey(),
  recipeId: text('recipe_id')
    .notNull()
    .references(() => recipes.id, { onDelete: 'cascade' }),
  /** Set when a review was reported rather than the recipe. */
  reviewId: text('review_id').references(() => reviews.id, { onDelete: 'cascade' }),
  reason: text('reason').notNull(),
  createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
})

export const recipeRelations = relations(recipes, ({ many }) => ({
  images: many(images),
  reviews: many(reviews),
}))
export const imageRelations = relations(images, ({ one }) => ({
  recipe: one(recipes, { fields: [images.recipeId], references: [recipes.id] }),
}))
