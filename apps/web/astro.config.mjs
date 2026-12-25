import node from '@astrojs/node'
import { defineConfig } from 'astro/config'

// Rendered on the server so pages always show the current gallery, and the
// browser gets plain HTML and CSS: no client JavaScript, no analytics, no
// third-party requests apart from the images, which come from our own bucket.
export default defineConfig({
  output: 'server',
  adapter: node({ mode: 'standalone' }),
  server: { host: true, port: Number(process.env.PORT ?? 4321) },
  security: { checkOrigin: true },
})
