import { serve } from '@hono/node-server'
import { createApp } from './app.ts'
import { connect } from './db/client.ts'
import { readEnv } from './env.ts'
import { R2Store } from './storage.ts'
import { RecipeStore } from './store.ts'

const env = readEnv()
const { db, close } = connect(env.DATABASE_URL)
const blobs = R2Store.fromEnv(env)
const store = new RecipeStore(db, (key) => blobs?.publicUrl(key) ?? key)

const app = createApp({
  store,
  blobs,
  uploadSecret: env.UPLOAD_TOKEN_SECRET,
  hashPepper: env.HASH_PEPPER,
  adminToken: env.ADMIN_TOKEN,
  corsOrigins: env.CORS_ORIGINS?.split(',')
    .map((o) => o.trim())
    .filter(Boolean),
})

// Railway's private network is IPv6, so listen on :: (it takes IPv4 too).
const server = serve({ fetch: app.fetch, port: env.PORT, hostname: '::' }, (info) => {
  console.log(`api listening on ${info.port}${blobs ? '' : ' (images off: S3_BUCKET is not set)'}`)
})

for (const signal of ['SIGINT', 'SIGTERM'] as const) {
  process.on(signal, () => {
    server.close()
    void close().then(() => process.exit(0))
  })
}
