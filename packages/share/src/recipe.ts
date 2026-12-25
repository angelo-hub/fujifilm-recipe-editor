import { z } from 'zod'

// The recipe as it is shared. Field names and values match the firmware's
// firmware/data/recipes.json, the app's packages/recipes (recipe.ts) and the
// protocol, so a recipe goes from the phone to the site and back unchanged.
// Keep the three in step.

export const FILMS = [
  'Provia',
  'Velvia',
  'Astia',
  'Pro Neg Hi',
  'Pro Neg Std',
  'Monochrome',
  'Mono+Ye',
  'Mono+R',
  'Mono+G',
  'Sepia',
  'Classic Chrome',
  'Acros',
  'Acros+Ye',
  'Acros+R',
  'Acros+G',
  'Eterna',
  'Classic Neg',
  'Eterna Bleach',
  'Nostalgic Neg',
  'Reala Ace',
] as const

export const GRAINS = ['off', 'weak-small', 'strong-small', 'weak-large', 'strong-large'] as const
export const LEVELS = ['off', 'weak', 'strong'] as const
export const WB_MODES = [
  'auto',
  'auto-white',
  'auto-ambience',
  'daylight',
  'shade',
  'incandescent',
  'fluor1',
  'fluor2',
  'fluor3',
  'underwater',
] as const
export const DR_PRIORITIES = ['off', 'weak', 'strong', 'auto'] as const

/** A number in [min, max] that lands on a multiple of step from min (highlight and shadow go in halves). */
const stepped = (min: number, max: number, step: number) =>
  z
    .number()
    .min(min)
    .max(max)
    .refine((v) => Math.abs(Math.round((v - min) / step) * step - (v - min)) < 1e-9, {
      message: `must be in steps of ${step}`,
    })

export const shootingSchema = z.strictObject({
  iso: z
    .strictObject({
      auto: z.boolean(),
      min: z.number().int().min(64).max(51200).optional(),
      max: z.number().int().min(64).max(51200).optional(),
    })
    .optional(),
  ev: z.tuple([z.number().min(-5).max(5), z.number().min(-5).max(5)]).optional(),
  dr_priority: z.enum(DR_PRIORITIES).optional(),
})

export const recipeSchema = z.strictObject({
  name: z.string().trim().min(1).max(40),
  film: z.enum(FILMS),
  grain: z.enum(GRAINS).optional(),
  color_chrome: z.enum(LEVELS).optional(),
  fx_blue: z.enum(LEVELS).optional(),
  wb: z.union([z.enum(WB_MODES), z.number().int().min(2500).max(10000)]).optional(),
  wb_shift: z.tuple([z.number().int().min(-9).max(9), z.number().int().min(-9).max(9)]).optional(),
  dr: z.union([z.literal(0), z.literal(100), z.literal(200), z.literal(400)]).optional(),
  highlight: stepped(-2, 4, 0.5).optional(),
  shadow: stepped(-2, 4, 0.5).optional(),
  color: z.number().int().min(-4).max(4).optional(),
  sharpness: z.number().int().min(-4).max(4).optional(),
  nr: z.number().int().min(-4).max(4).optional(),
  clarity: z.number().int().min(-5).max(5).optional(),
  shoot: shootingSchema.optional(),
})

export type Recipe = z.infer<typeof recipeSchema>
