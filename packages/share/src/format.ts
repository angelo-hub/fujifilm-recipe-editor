import type { Recipe } from './recipe.ts'
import { BASE_LABELS, SYSTEM_LABELS, type SharedSettings } from './systems.ts'

// Settings as people read them, for the site. Mirrors format.ts and share.ts in
// the app's packages/recipes. Once the app moves into this repo, use those
// instead of this copy.

const MONO = new Set([
  'Monochrome',
  'Mono+Ye',
  'Mono+R',
  'Mono+G',
  'Sepia',
  'Acros',
  'Acros+Ye',
  'Acros+R',
  'Acros+G',
])

export const isMono = (film: string) => MONO.has(film)

/** +1.5, -2, 0: how the camera shows tone values. */
export function formatSigned(v: number): string {
  if (v === 0) return '0'
  const s = Number.isInteger(v) ? String(Math.abs(v)) : Math.abs(v).toFixed(1)
  return `${v > 0 ? '+' : '-'}${s}`
}

const GRAIN: Record<string, string> = {
  off: 'Off',
  'weak-small': 'Weak, small',
  'strong-small': 'Strong, small',
  'weak-large': 'Weak, large',
  'strong-large': 'Strong, large',
}
const LEVEL: Record<string, string> = { off: 'Off', weak: 'Weak', strong: 'Strong', auto: 'Auto' }
const WB: Record<string, string> = {
  auto: 'Auto',
  'auto-white': 'Auto (white priority)',
  'auto-ambience': 'Auto (ambience priority)',
  daylight: 'Daylight',
  shade: 'Shade',
  incandescent: 'Incandescent',
  fluor1: 'Fluorescent 1',
  fluor2: 'Fluorescent 2',
  fluor3: 'Fluorescent 3',
  underwater: 'Underwater',
}

export const wbLabel = (wb: string | number) => (typeof wb === 'number' ? `${wb}K` : (WB[wb] ?? wb))

/** EV the way the camera shows it: 0, +1/3, -2/3, +1, +1 1/3. */
export function evLabel(ev: number): string {
  const thirds = Math.round(ev * 3)
  if (thirds === 0) return '0'
  const whole = Math.floor(Math.abs(thirds) / 3)
  const rest = Math.abs(thirds) % 3
  const frac = rest === 0 ? '' : `${rest}/3`
  return `${thirds > 0 ? '+' : '-'}${whole > 0 ? whole : ''}${whole > 0 && frac ? ' ' : ''}${frac}`
}

export interface SettingLine {
  label: string
  value: string
}

/** Every setting as label / value rows, in the camera menu's order, then the shooting notes. */
export function describe(r: Recipe): SettingLine[] {
  const mono = isMono(r.film)
  const [red, blue] = r.wb_shift ?? [0, 0]
  const lines: SettingLine[] = [
    { label: 'Film simulation', value: r.film },
    { label: 'Grain', value: GRAIN[r.grain ?? 'off']! },
  ]
  if (!mono) {
    lines.push({ label: 'Color Chrome', value: LEVEL[r.color_chrome ?? 'off']! })
    lines.push({ label: 'Color Chrome FX Blue', value: LEVEL[r.fx_blue ?? 'off']! })
  }
  const shift = mono ? '' : `  R${formatSigned(red)} B${formatSigned(blue)}`
  lines.push({ label: 'White balance', value: `${wbLabel(r.wb ?? 'auto')}${shift}` })
  lines.push({ label: 'Dynamic range', value: r.dr ? `DR${r.dr}` : 'Unchanged' })
  lines.push({ label: 'Highlight', value: formatSigned(r.highlight ?? 0) })
  lines.push({ label: 'Shadow', value: formatSigned(r.shadow ?? 0) })
  if (!mono) lines.push({ label: 'Color', value: formatSigned(r.color ?? 0) })
  lines.push({ label: 'Sharpness', value: formatSigned(r.sharpness ?? 0) })
  lines.push({ label: 'Noise reduction', value: formatSigned(r.nr ?? 0) })
  lines.push({ label: 'Clarity', value: formatSigned(r.clarity ?? 0) })
  const s = r.shoot
  if (s?.iso) {
    const { auto, min, max } = s.iso
    const iso = !auto
      ? `ISO ${min ?? max ?? ''}`.trim()
      : min !== undefined && max !== undefined
        ? `Auto, ${min}–${max}`
        : max !== undefined
          ? `Auto, up to ${max}`
          : min !== undefined
            ? `Auto, from ${min}`
            : 'Auto'
    lines.push({ label: 'ISO', value: iso })
  }
  if (s?.ev) {
    const [from, to] = s.ev
    lines.push({
      label: 'Exposure compensation',
      value: from === to ? evLabel(from) : `${evLabel(from)} to ${evLabel(to)}`,
    })
  }
  if (s?.dr_priority) lines.push({ label: 'D-Range Priority', value: LEVEL[s.dr_priority]! })
  return lines
}

/** One short line for cards: "Classic Chrome · Auto R+2 B-4 · DR400". */
export function summary(r: Recipe): string {
  const [red, blue] = r.wb_shift ?? [0, 0]
  const shift =
    isMono(r.film) || (red === 0 && blue === 0)
      ? ''
      : ` R${formatSigned(red)} B${formatSigned(blue)}`
  const parts = [r.film, `${wbLabel(r.wb ?? 'auto')}${shift}`]
  if (r.dr) parts.push(`DR${r.dr}`)
  return parts.join(' · ')
}

/**
 * The recipe as the "Label: value" text the app's importer reads (importText.ts
 * in packages/recipes), wrapped in the app's link scheme.
 */
export function appImportLink(r: Recipe): string {
  const mono = isMono(r.film)
  const [red, blue] = r.wb_shift ?? [0, 0]
  const lines = [
    `Name: ${r.name}`,
    `Film Simulation: ${r.film}`,
    `Grain Effect: ${GRAIN[r.grain ?? 'off']}`,
  ]
  if (!mono) {
    lines.push(`Color Chrome Effect: ${LEVEL[r.color_chrome ?? 'off']}`)
    lines.push(`Color Chrome FX Blue: ${LEVEL[r.fx_blue ?? 'off']}`)
  }
  const shift = mono ? '' : `, ${formatSigned(red)} Red & ${formatSigned(blue)} Blue`
  lines.push(`White Balance: ${wbLabel(r.wb ?? 'auto')}${shift}`)
  if (r.dr) lines.push(`Dynamic Range: DR${r.dr}`)
  lines.push(`Highlight: ${formatSigned(r.highlight ?? 0)}`)
  lines.push(`Shadow: ${formatSigned(r.shadow ?? 0)}`)
  if (!mono) lines.push(`Color: ${formatSigned(r.color ?? 0)}`)
  lines.push(`Sharpness: ${formatSigned(r.sharpness ?? 0)}`)
  lines.push(`High ISO NR: ${formatSigned(r.nr ?? 0)}`)
  lines.push(`Clarity: ${formatSigned(r.clarity ?? 0)}`)
  return `fujirecipes://import?text=${encodeURIComponent(lines.join('\n'))}`
}

/** Rows for any shared recipe: the Fujifilm settings, or the look's base and adjustments. */
export function describeSettings(s: SharedSettings): SettingLine[] {
  if (s.system === 'fujifilm') return describe(s.recipe)
  return [{ label: BASE_LABELS[s.system], value: s.look.base }, ...s.look.settings]
}

/** One short line for cards: the Fujifilm summary, or "Nikon · Flexible Color". */
export function summarizeSettings(s: SharedSettings): string {
  return s.system === 'fujifilm' ? summary(s.recipe) : `${SYSTEM_LABELS[s.system]} · ${s.look.base}`
}
