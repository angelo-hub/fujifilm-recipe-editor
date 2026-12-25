# Production image for @fuji/api. Build from the repo root:
#   docker build -f apps/api/Dockerfile .
# Railway builds it this way (apps/api/railway.json).

FROM node:24.16.0-slim AS base
ENV CI=true
RUN npm install -g pnpm@12.16.1
WORKDIR /app

# Every workspace manifest is copied so --frozen-lockfile sees the workspace the
# lockfile was written for; only this app's graph is installed.
FROM base AS manifests
COPY package.json pnpm-lock.yaml pnpm-workspace.yaml ./
COPY apps/api/package.json apps/api/
COPY apps/web/package.json apps/web/
COPY packages/share/package.json packages/share/
COPY firmware/package.json firmware/

FROM manifests AS build
RUN pnpm install --frozen-lockfile --filter "@fuji/api..."
COPY tsconfig.base.json ./
COPY packages/share packages/share
COPY apps/api apps/api
RUN pnpm --filter @fuji/api build

FROM manifests AS runtime
ENV NODE_ENV=production
RUN pnpm install --frozen-lockfile --prod --filter "@fuji/api..."
COPY packages/share packages/share
COPY --from=build /app/apps/api/dist apps/api/dist
# SQL migrations, applied by dist/migrate.js in Railway's pre-deploy step.
COPY apps/api/drizzle apps/api/drizzle
USER node
WORKDIR /app/apps/api
CMD ["node", "dist/index.js"]
