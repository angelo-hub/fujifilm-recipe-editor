// Applies drizzle/ migrations. Railway runs this as the pre-deploy command.
import { fileURLToPath } from 'node:url'
import { migrate } from 'drizzle-orm/postgres-js/migrator'
import { drizzle } from 'drizzle-orm/postgres-js'
import postgres from 'postgres'

const url = process.env.DATABASE_URL
if (!url) throw new Error('DATABASE_URL is not set')
const sql = postgres(url, { max: 1 })
const folder = process.env.MIGRATIONS_DIR ?? fileURLToPath(new URL('../drizzle', import.meta.url))
await migrate(drizzle(sql), { migrationsFolder: folder })
await sql.end()
console.log('migrations applied')
