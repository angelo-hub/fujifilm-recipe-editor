import { serve } from '@hono/node-server'
import { createApp } from './app.ts'
import { SWEEP_INTERVAL_MS, sweep } from './cleanup.ts'
import { connect } from './db/client.ts'
import { readEnv } from './env.ts'
import { R2Store } from './storage.ts'
import { RecipeStore } from './store.ts'

const env = readEnv()
const { db, close } = connect(env.DATABASE_URL)
const blobs = R2Store.fromEnv(env)
const store = new RecipeStore(db, (key) => blobs?.publicUrl(key) ?? key)
const today = () => new Date().toISOString().slice(0, 10)

const app = createApp({
  store,
  blobs,
  uploadSecret: env.UPLOAD_TOKEN_SECRET,
  hashPepper: env.HASH_PEPPER,
  adminToken: env.ADMIN_TOKEN,
  proxySecret: env.PROXY_SECRET,
  corsOrigins: env.CORS_ORIGINS?.split(',')
    .map((o) => o.trim())
    .filter(Boolean),
})

// Railway's private network is IPv6, so listen on :: (it takes IPv4 too).
const server = serve({ fetch: app.fetch, port: env.PORT, hostname: '::' }, (info) => {
  console.log(`api listening on ${info.port}${blobs ? '' : ' (images off: S3_BUCKET is not set)'}`)
})

// The janitor: queued bucket deletions and old upload counts (cleanup.ts).
const runSweep = () =>
  sweep(store, blobs, today()).catch((err) => console.error('cleanup sweep failed', err))
void runSweep()
const sweeper = setInterval(runSweep, SWEEP_INTERVAL_MS)

/** How long requests in flight get to finish on shutdown. */
const DRAIN_MS = 10_000

let stopping = false
function shutdown() {
  if (stopping) return
  stopping = true
  clearInterval(sweeper)
  // Requests in flight may still need the database, so it closes only once
  // the server has drained, or after DRAIN_MS at the latest.
  setTimeout(() => {
    console.error('shutdown: requests still running after the drain timeout')
    process.exit(1)
  }, DRAIN_MS).unref()
  server.close(() => {
    void close().then(() => process.exit(0))
  })
}
process.on('SIGINT', shutdown)
process.on('SIGTERM', shutdown)
