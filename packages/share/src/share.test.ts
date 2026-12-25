import { readFileSync } from 'node:fs'
import { describe, expect, it } from 'vitest'
import { describeSettings, publishRequestSchema, recipeSchema, summarizeSettings } from './index.ts'

const firmwareRecipes = JSON.parse(
  readFileSync(new URL('../../../firmware/data/recipes.json', import.meta.url), 'utf8'),
) as { recipes: unknown[] }

describe('recipeSchema', () => {
  it('accepts every built-in firmware recipe', () => {
    for (const r of firmwareRecipes.recipes) expect(recipeSchema.parse(r)).toEqual(r)
  })

  it('takes highlight and shadow in halves only', () => {
    const base = { name: 'x', film: 'Provia' }
    expect(recipeSchema.safeParse({ ...base, highlight: 1.5 }).success).toBe(true)
    expect(recipeSchema.safeParse({ ...base, highlight: 1.25 }).success).toBe(false)
    expect(recipeSchema.safeParse({ ...base, shadow: 5 }).success).toBe(false)
  })

  it('takes a Kelvin white balance in range', () => {
    const base = { name: 'x', film: 'Provia' }
    expect(recipeSchema.safeParse({ ...base, wb: 5200 }).success).toBe(true)
    expect(recipeSchema.safeParse({ ...base, wb: 20000 }).success).toBe(false)
  })

  it('rejects fields it does not know', () => {
    expect(recipeSchema.safeParse({ name: 'x', film: 'Provia', gps: '1,2' }).success).toBe(false)
  })
})

describe('publishRequestSchema', () => {
  it('normalizes tags', () => {
    const r = publishRequestSchema.parse({
      settings: { system: 'fujifilm', recipe: { name: 'x', film: 'Velvia' } },
      tags: ['  Golden Hour '],
    })
    expect(r.tags).toEqual(['golden hour'])
  })

  it('takes a look for other cameras, with a title', () => {
    const look = {
      system: 'nikon',
      look: { base: 'Flexible Color', settings: [{ label: 'Contrast', value: '+1' }] },
    }
    expect(publishRequestSchema.safeParse({ settings: look }).success).toBe(false)
    const r = publishRequestSchema.parse({ settings: look, title: 'Kodak-ish' })
    expect(describeSettings(r.settings)).toEqual([
      { label: 'Picture Control', value: 'Flexible Color' },
      { label: 'Contrast', value: '+1' },
    ])
    expect(summarizeSettings(r.settings)).toBe('Nikon · Flexible Color')
  })

  it('keeps Fujifilm recipes strict and other systems out of the Fujifilm shape', () => {
    const fujiLook = { system: 'fujifilm', look: { base: 'Velvia', settings: [] } }
    expect(publishRequestSchema.safeParse({ settings: fujiLook, title: 't' }).success).toBe(false)
    const nikonRecipe = { system: 'nikon', recipe: { name: 'x', film: 'Velvia' } }
    expect(publishRequestSchema.safeParse({ settings: nikonRecipe, title: 't' }).success).toBe(
      false,
    )
  })
})

describe('format', () => {
  it('describes a recipe the way the app does', async () => {
    const { describe: rows, summary } = await import('./format.ts')
    const r = recipeSchema.parse(firmwareRecipes.recipes[0])
    expect(summary(r)).toBe('Classic Chrome · Auto R+2 B-4 · DR400')
    expect(rows(r).find((l) => l.label === 'Highlight')?.value).toBe('-1')
  })
})
