import { z } from 'zod'
import { sharedSettingsSchema, type SharedSettings } from './systems.ts'

// Sharing is opt-in and anonymous. Nothing leaves the phone until its owner
// publishes a recipe. Publishing returns a manage token that only the phone
// keeps, and the server stores just its hash. There are no accounts, no email
// addresses and no cookies. The token is the only way to edit or delete.
//
// Writes also carry an anonymous device key (DEVICE_KEY_HEADER): random bytes
// the app makes once and keeps on the phone, never derived from the hardware.
// The server only stores keyed hashes of it. Those hashes are scoped per recipe
// for reviews and library adds, so one device's activity can't be linked across
// recipes, and scoped per day for upload limits. The key lets the server count
// one rating and one library add per person, and cap uploads per person per
// day, without knowing who anyone is.

export const DEVICE_KEY_HEADER = 'X-Device-Key'
/** A device key: 32 random bytes as base64url (43 characters). */
export const deviceKeySchema = z.string().regex(/^[A-Za-z0-9_-]{43}$/, '32 random bytes, base64url')

/** What one device may do per UTC day. */
export const DAILY_QUOTAS = {
  recipes: 10,
  images: 40,
  reviews: 50,
} as const
export type QuotaKind = keyof typeof DAILY_QUOTAS

/** What a sample photo shows, so people can see how the look holds up on a given subject. */
export const IMAGE_SUBJECTS = [
  'portrait',
  'street',
  'landscape',
  'nature',
  'architecture',
  'night',
  'indoor',
  'food',
  'travel',
  'other',
] as const
export type ImageSubject = (typeof IMAGE_SUBJECTS)[number]

export const LIMITS = {
  titleMax: 80,
  descriptionMax: 1000,
  authorMax: 40,
  tagsMax: 8,
  tagMax: 24,
  imagesPerRecipe: 6,
  captionMax: 140,
  reviewMax: 1000,
  /** Upload size the presigned PUT allows. The stored copy is re-encoded and much smaller. */
  uploadBytesMax: 15 * 1024 * 1024,
  /** Longest edge of the stored image, in pixels. */
  imageEdgeMax: 2048,
} as const

export const UPLOAD_CONTENT_TYPES = ['image/jpeg', 'image/png', 'image/webp', 'image/heic'] as const
export type UploadContentType = (typeof UPLOAD_CONTENT_TYPES)[number]

const tag = z
  .string()
  .trim()
  .toLowerCase()
  .min(1)
  .max(LIMITS.tagMax)
  .regex(/^[a-z0-9][a-z0-9 -]*$/, 'letters, digits, spaces and dashes')

const publishFields = {
  settings: sharedSettingsSchema,
  /** Display title. Fujifilm recipes default to the recipe name (the camera keeps 14 characters). */
  title: z.string().trim().min(1).max(LIMITS.titleMax).optional(),
  description: z.string().trim().max(LIMITS.descriptionMax).optional(),
  /** A display name of the author's choosing. Leave it out to publish anonymously. */
  author: z.string().trim().min(1).max(LIMITS.authorMax).optional(),
  tags: z.array(tag).max(LIMITS.tagsMax).optional(),
  /** Camera the recipe was made for, e.g. "X-M5" or "Z f". */
  camera: z.string().trim().min(1).max(24).optional(),
}

export const publishRequestSchema = z
  .strictObject(publishFields)
  .refine((r) => r.settings.system === 'fujifilm' || r.title !== undefined, {
    path: ['title'],
    message: 'a title is required for recipes other than Fujifilm',
  })
export type PublishRequest = z.infer<typeof publishRequestSchema>

/** Update: the same fields, all optional. Sending `settings` replaces them whole. */
export const updateRequestSchema = z.strictObject(publishFields).partial()
export type UpdateRequest = z.infer<typeof updateRequestSchema>

export const imageUploadRequestSchema = z.strictObject({
  contentType: z.enum(UPLOAD_CONTENT_TYPES),
  size: z.number().int().min(1).max(LIMITS.uploadBytesMax),
})
export type ImageUploadRequest = z.infer<typeof imageUploadRequestSchema>

export const imageCompleteRequestSchema = z.strictObject({
  /** The token from the upload answer. */
  token: z.string().min(1),
  caption: z.string().trim().max(LIMITS.captionMax).optional(),
  subjects: z.array(z.enum(IMAGE_SUBJECTS)).max(3).optional(),
})
export type ImageCompleteRequest = z.infer<typeof imageCompleteRequestSchema>

export interface SharedImage {
  id: string
  url: string
  width: number
  height: number
  caption: string | null
  subjects: ImageSubject[]
}

export interface SharedRecipe {
  id: string
  title: string
  description: string | null
  author: string | null
  tags: string[]
  camera: string | null
  settings: SharedSettings
  images: SharedImage[]
  stats: RecipeStats
  createdAt: string
  updatedAt: string
}

export interface RecipeStats {
  /** Mean rating, 1–5, or null before the first review. */
  ratingAverage: number | null
  ratingCount: number
  /** Devices that added the recipe to their library from a share. */
  libraryCount: number
}

export const RECIPE_SORTS = ['new', 'popular', 'top'] as const
export type RecipeSort = (typeof RECIPE_SORTS)[number]

export const reviewRequestSchema = z.strictObject({
  rating: z.number().int().min(1).max(5),
  body: z.string().trim().max(LIMITS.reviewMax).optional(),
  /** A display name of the reviewer's choosing. Leave it out to review anonymously. */
  author: z.string().trim().min(1).max(LIMITS.authorMax).optional(),
})
export type ReviewRequest = z.infer<typeof reviewRequestSchema>

export interface SharedReview {
  id: string
  rating: number
  body: string | null
  author: string | null
  createdAt: string
  updatedAt: string
}

export interface ReviewPage {
  reviews: SharedReview[]
  nextCursor: string | null
}

export interface PublishResponse {
  recipe: SharedRecipe
  /** Keep this on the device. It is shown once and is the only way to edit or delete. */
  manageToken: string
}

export interface ImageUploadResponse {
  /** PUT the bytes here with exactly these headers. */
  url: string
  headers: Record<string, string>
  /** Pass to the complete call once the PUT has finished. */
  token: string
  expiresAt: string
}

export interface RecipePage {
  recipes: SharedRecipe[]
  /** Pass as `cursor` for the next page; null on the last one. */
  nextCursor: string | null
}
