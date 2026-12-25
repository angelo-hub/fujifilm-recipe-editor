import { relations } from 'drizzle-orm'
import { index, integer, jsonb, pgTable, text, timestamp } from 'drizzle-orm/pg-core'
import type { Recipe } from '@fuji/share'

// Only what the author chose to publish is stored. There is no user table:
// a recipe is owned by whoever holds its manage token, whose SHA-256 is kept
// here. Requests are never tied to an IP address, device or account.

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
    createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
    updatedAt: timestamp('updated_at', { withTimezone: true }).notNull().defaultNow(),
  },
  (t) => [index('recipes_created_idx').on(t.createdAt, t.id), index('recipes_film_idx').on(t.film)],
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

/** Reports from the site's "report" link. Nothing about the reporter is kept. */
export const reports = pgTable('reports', {
  id: text('id').primaryKey(),
  recipeId: text('recipe_id')
    .notNull()
    .references(() => recipes.id, { onDelete: 'cascade' }),
  reason: text('reason').notNull(),
  createdAt: timestamp('created_at', { withTimezone: true }).notNull().defaultNow(),
})

export const recipeRelations = relations(recipes, ({ many }) => ({ images: many(images) }))
export const imageRelations = relations(images, ({ one }) => ({
  recipe: one(recipes, { fields: [images.recipeId], references: [recipes.id] }),
}))
