import { z } from 'zod'

const optional = z
  .string()
  .optional()
  .transform((v) => (v === '' ? undefined : v))

const schema = z.object({
  PORT: z.coerce.number().int().default(3000),
  DATABASE_URL: z.string().min(1),
  /** Signs image upload tokens. Any long random string; rotating it only voids uploads in flight. */
  UPLOAD_TOKEN_SECRET: z.string().min(32),
  /**
   * Keys the hashes of device keys (ids.ts deviceHash). Any long random string. Changing it
   * forgets who already rated or added what, so people could do it once more.
   */
  HASH_PEPPER: z.string().min(32),
  /** Lets the operator take down reported recipes. Leave unset to turn moderation off. */
  ADMIN_TOKEN: optional,
  /** Shared with the web service (API_PROXY_SECRET there): lets it pass visitors' addresses. */
  PROXY_SECRET: z
    .string()
    .min(32)
    .optional()
    .or(z.literal('').transform(() => undefined)),
  /** Comma-separated origins allowed to call the API from a browser (the site). */
  CORS_ORIGINS: optional,
  // Cloudflare R2 (any S3-compatible store works; RustFS locally). Leave S3_BUCKET unset to run
  // without images.
  S3_ENDPOINT: optional,
  S3_REGION: z.string().default('auto'),
  S3_BUCKET: optional,
  S3_ACCESS_KEY_ID: optional,
  S3_SECRET_ACCESS_KEY: optional,
  /** Public base URL of the bucket (R2 custom domain), where stored images are read from. */
  S3_PUBLIC_URL: optional,
  S3_FORCE_PATH_STYLE: z
    .enum(['true', 'false'])
    .default('false')
    .transform((v) => v === 'true'),
})

export type Env = z.infer<typeof schema>

export function readEnv(source: NodeJS.ProcessEnv = process.env): Env {
  const parsed = schema.safeParse(source)
  if (!parsed.success) {
    const fields = parsed.error.issues.map((i) => i.path.join('.')).join(', ')
    throw new Error(`invalid environment: ${fields}`)
  }
  return parsed.data
}
