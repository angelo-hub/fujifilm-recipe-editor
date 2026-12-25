# Production image for @fuji/web. Build from the repo root:
#   docker build -f apps/web/Dockerfile .
# Railway builds it this way (apps/web/railway.json).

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
RUN pnpm install --frozen-lockfile --filter "@fuji/web..."
COPY tsconfig.base.json ./
COPY packages/share packages/share
COPY apps/web apps/web
RUN pnpm --filter @fuji/web build

FROM manifests AS runtime
ENV NODE_ENV=production
RUN pnpm install --frozen-lockfile --prod --filter "@fuji/web..."
COPY packages/share packages/share
COPY --from=build /app/apps/web/dist apps/web/dist
ENV HOST=0.0.0.0
USER node
WORKDIR /app/apps/web
CMD ["node", "dist/server/entry.mjs"]
