import { readFileSync } from 'node:fs'
import { describe, expect, it } from 'vitest'
import { publishRequestSchema, recipeSchema } from './index.ts'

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
      recipe: { name: 'x', film: 'Velvia' },
      tags: ['  Golden Hour '],
    })
    expect(r.tags).toEqual(['golden hour'])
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
