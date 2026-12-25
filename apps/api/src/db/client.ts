import type { PgDatabase, PgQueryResultHKT } from 'drizzle-orm/pg-core'
import { drizzle } from 'drizzle-orm/postgres-js'
import postgres from 'postgres'
import * as schema from './schema.ts'

/** Any Drizzle Postgres database with our schema: postgres.js in production, PGlite in tests. */
export type Db = PgDatabase<PgQueryResultHKT, typeof schema>

export function connect(url: string): { db: Db; close: () => Promise<void> } {
  const sql = postgres(url, { max: 10 })
  return { db: drizzle(sql, { schema }), close: () => sql.end() }
}

export { schema }
