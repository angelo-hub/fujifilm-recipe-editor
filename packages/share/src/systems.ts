import { z } from 'zod'
import { recipeSchema } from './recipe.ts'

// Camera systems a shared recipe can be for. Fujifilm recipes use the strict
// model in recipe.ts, because the remote writes them to the camera. Every other
// system is a display-only "look": a base preset plus the adjustments as
// label/value rows, for people to dial in by hand. A system graduates to a
// strict schema of its own when the remote can write to it (Nikon is next in
// ROADMAP.md). Until then we don't encode each maker's parameter ranges.

export const CAMERA_SYSTEMS = [
  'fujifilm',
  'nikon',
  'sony',
  'ricoh',
  'om-system',
  'panasonic',
  'canon',
  'other',
] as const
export type CameraSystem = (typeof CAMERA_SYSTEMS)[number]
export type ManualSystem = Exclude<CameraSystem, 'fujifilm'>
export const MANUAL_SYSTEMS = CAMERA_SYSTEMS.filter((s): s is ManualSystem => s !== 'fujifilm')

export const SYSTEM_LABELS: Record<CameraSystem, string> = {
  fujifilm: 'Fujifilm',
  nikon: 'Nikon',
  sony: 'Sony',
  ricoh: 'Ricoh GR',
  'om-system': 'OM System / Olympus',
  panasonic: 'Panasonic Lumix',
  canon: 'Canon',
  other: 'Other',
}

/** What each maker calls its looks, for form labels. */
export const BASE_LABELS: Record<CameraSystem, string> = {
  fujifilm: 'Film simulation',
  nikon: 'Picture Control',
  sony: 'Creative Look',
  ricoh: 'Image Control',
  'om-system': 'Picture Mode',
  panasonic: 'Photo Style',
  canon: 'Picture Style',
  other: 'Base look',
}

/**
 * Common base presets per system, offered as suggestions in forms. The base is
 * free text, so a preset added by new camera firmware doesn't need a release.
 */
export const BASE_SUGGESTIONS: Record<ManualSystem, readonly string[]> = {
  nikon: [
    'Auto',
    'Standard',
    'Neutral',
    'Vivid',
    'Monochrome',
    'Flat Monochrome',
    'Deep Tone Monochrome',
    'Portrait',
    'Rich Tone Portrait',
    'Landscape',
    'Flat',
    'Flexible Color',
    'Dream',
    'Morning',
    'Pop',
    'Sunday',
    'Somber',
    'Dramatic',
    'Silence',
    'Bleached',
    'Melancholic',
    'Pure',
    'Denim',
    'Toy',
    'Sepia',
    'Blue',
    'Red',
    'Pink',
    'Charcoal',
    'Graphite',
    'Binary',
    'Carbon',
  ],
  sony: ['ST', 'PT', 'NT', 'VV', 'VV2', 'FL', 'FL2', 'FL3', 'IN', 'SH', 'BW', 'SE'],
  ricoh: [
    'Standard',
    'Vivid',
    'Monotone',
    'Soft Monotone',
    'Hard Monotone',
    'Hi-Contrast B&W',
    'Positive Film',
    'Negative Film',
    'Bleach Bypass',
    'Retro',
    'Cross Processing',
    'Cinema (Yellow)',
    'Cinema (Green)',
    'HDR Tone',
  ],
  'om-system': [
    'Natural',
    'Vivid',
    'Muted',
    'Portrait',
    'i-Enhance',
    'Monotone',
    'Color Profile Control',
    'Monochrome Profile Control',
    'Color Creator',
  ],
  panasonic: [
    'Standard',
    'Vivid',
    'Natural',
    'L.ClassicNeo',
    'Flat',
    'Landscape',
    'Portrait',
    'Monochrome',
    'L.Monochrome',
    'L.Monochrome D',
    'L.Monochrome S',
    'Leica Monochrome',
    'Real Time LUT',
  ],
  canon: [
    'Auto',
    'Standard',
    'Portrait',
    'Landscape',
    'Fine Detail',
    'Neutral',
    'Faithful',
    'Monochrome',
  ],
  other: [],
}

export const manualSettingSchema = z.strictObject({
  label: z.string().trim().min(1).max(40),
  value: z.string().trim().min(1).max(60),
})

/** A look for a camera the remote can't write to: shown as a card to dial in by hand. */
export const manualLookSchema = z.strictObject({
  base: z.string().trim().min(1).max(40),
  /** In the order the camera's menu lists them, e.g. Contrast "+1", White balance "5200K A2". */
  settings: z.array(manualSettingSchema).max(30),
})
export type ManualLook = z.infer<typeof manualLookSchema>

export const sharedSettingsSchema = z.discriminatedUnion('system', [
  z.strictObject({ system: z.literal('fujifilm'), recipe: recipeSchema }),
  z.strictObject({ system: z.enum(MANUAL_SYSTEMS), look: manualLookSchema }),
])
export type SharedSettings = z.infer<typeof sharedSettingsSchema>

/** The base preset a recipe starts from: the film simulation, or the look's base. */
export function baseOf(s: SharedSettings): string {
  return s.system === 'fujifilm' ? s.recipe.film : s.look.base
}
