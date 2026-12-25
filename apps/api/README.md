# Recipe sharing API

Opt-in sharing for Fuji Recipes. The remote, the app and the recipe library
work without it. Nothing reaches this server until someone taps share.

Hono on Node, Postgres through Drizzle, sample photos on Cloudflare R2. The
public gallery is [`apps/web`](../web). The request and response shapes live in
[`packages/share`](../../packages/share).

## Privacy model

- **No accounts.** Publishing returns a `manageToken`. The phone keeps it, and
  the server stores only its SHA-256. The token is the only way to edit or
  delete. Lose it and the recipe can only be removed through a report.
- **Anonymous device keys, never stored.** Writes carry `X-Device-Key`: 32
  random bytes the app makes once and keeps. The server stores only HMACs of it
  under `HASH_PEPPER`, with a different hash per recipe (reviews, library adds,
  the publisher's own device) and per day (upload limits). That is enough to
  count one rating and one library add per person and to cap uploads, while no
  row links one device's activity across recipes.
- **Photos lose their metadata.** Uploads are decoded and re-encoded to WebP
  (2048 px max) before they are published. EXIF, GPS, serial numbers and
  capture times are dropped, and a test checks this.
- **No IPs, cookies or analytics.** The write rate limit keys on a salted hash
  that lives in memory and is gone on restart. Logs record method, path and
  status only.
- **Deleting is real.** Deleting a recipe removes its rows at once and its R2
  objects right away, or on the next janitor sweep (every 10 minutes) if R2
  refuses. Pending bucket deletions are queued in the same transaction as the
  row deletion, so a failure can't leave public photos behind.

## API

| Method & path                                             | Auth                  | What                                                                                                         |
| --------------------------------------------------------- | --------------------- | ------------------------------------------------------------------------------------------------------------ |
| `GET /v1/recipes?system=&base=&tag=&sort=&cursor=&limit=` | none                  | paged; `sort` is `new`, `popular` (most library adds) or `top` (Bayesian rating)                             |
| `POST /v1/recipes`                                        | device                | `{ settings, title?, description?, author?, tags?, camera? }`; returns `{ recipe, manageToken }`             |
| `GET /v1/recipes/:id`                                     | none                  | one recipe with its images                                                                                   |
| `PATCH /v1/recipes/:id`                                   | manage token          | edit title, tags, settings…                                                                                  |
| `DELETE /v1/recipes/:id`                                  | manage or admin token | delete with its images                                                                                       |
| `POST /v1/recipes/:id/images`                             | manage token + device | `{ contentType, size }` → presigned PUT + upload token                                                       |
| `POST /v1/recipes/:id/images/complete`                    | manage token          | `{ token, caption?, subjects? }` → processes and publishes                                                   |
| `DELETE /v1/recipes/:id/images/:imageId`                  | manage or admin token | remove one image                                                                                             |
| `GET /v1/recipes/:id/reviews?cursor=`                     | none                  | newest first, paged                                                                                          |
| `PUT /v1/recipes/:id/review`                              | device                | `{ rating: 1–5, body?, author? }`; one per device, sending again replaces it; the publishing device gets 403 |
| `DELETE /v1/recipes/:id/review`                           | device                | remove your review                                                                                           |
| `DELETE /v1/recipes/:id/reviews/:reviewId`                | admin token           | take down a review                                                                                           |
| `PUT /v1/recipes/:id/library`                             | device                | count an add to a library (idempotent; the publisher doesn't count)                                          |
| `DELETE /v1/recipes/:id/library`                          | device                | undo it                                                                                                      |
| `POST /v1/recipes/:id/report`                             | none                  | `{ reason, reviewId? }`                                                                                      |
| `GET /v1/admin/reports`                                   | admin token           | latest reports                                                                                               |

`settings` says which camera system the recipe is for:

- `{ system: 'fujifilm', recipe }`: the strict Fujifilm model the remote writes
  to the camera (`packages/share/src/recipe.ts`).
- `{ system: 'nikon' | 'sony' | 'ricoh' | 'om-system' | 'panasonic' | 'canon' | 'other', look: { base, settings: [{ label, value }] } }`:
  a display-only look to dial in by hand, which needs a `title`. A system
  gets a strict schema of its own once the remote can write to it.

Tokens go in `Authorization: Bearer …`, the device key in `X-Device-Key`.
Every recipe carries `stats: { ratingAverage, ratingCount, libraryCount }`.

Limits per device per UTC day (`DAILY_QUOTAS` in packages/share): 10 recipes,
40 image uploads (counted when the upload URL is issued) and 50 reviews. The
salted per-connection limit (60 writes an hour) stays as a backstop against
anyone who keeps generating new device keys.

A recipe takes up to 6 images. Uploads
are JPEG, PNG or WebP up to 15 MB. HEIC isn't accepted (sharp's prebuilt
libvips can't decode it), so the app converts to JPEG before uploading.

### Image uploads

This follows CollabSync's R2 pattern. The phone PUTs the file straight to R2
through a presigned URL signed for one key under `tmp/uploads/`, one size and
one content type, so the bytes never pass through Railway. On `complete`, the
server reads the staged object back, re-encodes it, writes the public copy to
`images/<recipe>/<image>.webp` (cached as immutable) and deletes the staged
one. Clients can never write under `images/`.

## Local development

```sh
pnpm services:up                     # from the repo root: Postgres + RustFS
cp apps/api/.env.example apps/api/.env
pnpm --filter @fuji/api db:migrate
pnpm --filter @fuji/api dev
```

Tests run against PGlite (in-process Postgres) and an in-memory bucket, so
`pnpm --filter @fuji/api test` needs no Docker. After changing
`src/db/schema.ts`, run `pnpm --filter @fuji/api db:generate` and commit the
new migration in `drizzle/`.

## Deploying on Railway

One project with three services, all from this repo:

1. **Postgres:** add the Railway Postgres template.
2. **api:** a service from this repo with the root directory left at `/` and
   the config file set to `/apps/api/railway.json`. It builds
   `apps/api/Dockerfile` and runs migrations as the pre-deploy step. Variables:
   - `DATABASE_URL=${{Postgres.DATABASE_URL}}`
   - `UPLOAD_TOKEN_SECRET`: `openssl rand -base64 48`
   - `HASH_PEPPER`: `openssl rand -base64 48`. Keep it stable: changing it
     forgets who already rated or added what.
   - `ADMIN_TOKEN`: `openssl rand -base64 32` (for taking down reported recipes)
   - `CORS_ORIGINS`: the site's public URL
   - `PROXY_SECRET`: `openssl rand -base64 48`, also set as `API_PROXY_SECRET` on web, so
     reports sent through the site are rate-limited per visitor rather than per site
   - `S3_ENDPOINT=https://<account>.r2.cloudflarestorage.com`, `S3_BUCKET`,
     `S3_ACCESS_KEY_ID`, `S3_SECRET_ACCESS_KEY` (an R2 token with Object Read &
     Write on that bucket only), and `S3_PUBLIC_URL` (the bucket's custom domain)
   - Give it a public domain so the phone app can reach it.
3. **web:** config file `/apps/web/railway.json`, with
   `API_URL=http://${{api.RAILWAY_PRIVATE_DOMAIN}}:${{api.PORT}}` and
   `API_PROXY_SECRET=${{api.PROXY_SECRET}}`. Set `PORT`
   on the api service so that reference resolves. Give it a public domain.

`watchPatterns` in each `railway.json` limits redeploys to the files that
service is built from, so firmware or docs commits don't redeploy anything.

### R2 bucket

1. Create a bucket and connect a custom domain to it (Settings → Public
   access). That domain is `S3_PUBLIC_URL`. Only `images/` keys are ever linked
   publicly, and staged uploads use random keys nobody else learns.
2. Expire abandoned staged uploads once:
   `R2_ENDPOINT=… R2_BUCKET=… AWS_ACCESS_KEY_ID=… AWS_SECRET_ACCESS_KEY=… scripts/r2-lifecycle.sh`
   (needs an Admin Read & Write token; `--dry-run` prints the rule first).
3. The app uploads from native code, so the bucket needs no CORS rules.
