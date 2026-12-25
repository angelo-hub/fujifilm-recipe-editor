import { z } from 'zod'
import { recipeSchema } from './recipe.ts'

// Sharing is opt-in and anonymous. Nothing leaves the phone until its owner
// publishes a recipe. Publishing returns a manage token that only the phone
// keeps, and the server stores just its hash. There are no accounts, no email
// addresses and no cookies. The token is the only way to edit or delete.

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

export const publishRequestSchema = z.strictObject({
  recipe: recipeSchema,
  /** Display title. Defaults to the recipe name, which the camera cuts to 14 characters. */
  title: z.string().trim().min(1).max(LIMITS.titleMax).optional(),
  description: z.string().trim().max(LIMITS.descriptionMax).optional(),
  /** A display name of the author's choosing. Leave it out to publish anonymously. */
  author: z.string().trim().min(1).max(LIMITS.authorMax).optional(),
  tags: z.array(tag).max(LIMITS.tagsMax).optional(),
  /** Camera the recipe was made for, e.g. "X-M5". */
  camera: z.string().trim().min(1).max(24).optional(),
})
export type PublishRequest = z.infer<typeof publishRequestSchema>

/** Update: the same fields, all optional. */
export const updateRequestSchema = publishRequestSchema.partial()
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
  recipe: z.infer<typeof recipeSchema>
  images: SharedImage[]
  createdAt: string
  updatedAt: string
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
