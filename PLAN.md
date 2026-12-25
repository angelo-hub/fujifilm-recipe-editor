# Long-term plan

Where the project is heading beyond the current pull requests. Items move from
here into issues and PRs when someone picks them up.

## Principles

- **Local first.** The remote, the app and the recipe library work offline and
  never need the server.
- **Opt-in sharing.** Nothing leaves the phone until its owner publishes.
- **Collect as little as possible.** There are no accounts by default. Device
  keys are stored only as scoped hashes, photo metadata is stripped, and there
  are no IPs, cookies or analytics. Any new feature has to fit these rules or
  say plainly where it departs from them.

## Next up

1. **Bring the app into the monorepo.** Import fuji-recipe-sync with its history
   as `apps/mobile` plus its `packages/*`, once its open PRs land. Then replace
   `packages/share/src/format.ts` with the app's `packages/recipes`.
2. **Sharing in the app** (the API is ready):
   - Generate the anonymous device key once and keep it in the keychain.
   - Publish, edit and delete, keeping each recipe's manage token on the phone.
   - Upload photos, converting HEIC to JPEG first.
   - Report library adds, with a setting to turn that off (the privacy page
     promises one).
   - Rate and review.
3. **Back up keys with the platform's encrypted sync** (iCloud Keychain, Android
   Block Store), so a new phone keeps its manage tokens and device key without
   an account.
4. **Deploy** the api and web services and Postgres on Railway, plus the R2
   bucket with its custom domain and the `scripts/r2-lifecycle.sh` rule. Add
   scheduled Postgres backups.

## Creators

### Tip link / tip jar

Creators can add a tip link (Ko-fi, Buy Me a Coffee, Patreon, a Stripe Payment
Link…) that shows on their recipes in the gallery and the app.

- We only display the link. Money never passes through us, so there's no
  payments, tax or app-store purchase work.
- An optional `https` URL per recipe at first, or per author once accounts
  exist. Validate the scheme and length, and consider an allowlist of known
  tip platforms to limit phishing links.
- Label it clearly as the creator's own link, and let the admin remove it
  through the existing report flow.
- **Why first:** it shows whether people will pay for recipes before anything
  heavier gets built.

### Premium recipes (later, if tips show demand)

People selling recipes to each other.

- **Payments:** Stripe Connect (Express). Stripe holds seller identity checks
  and payouts, and we handle tax with Stripe Tax.
- **App-store rules are the main risk.** Digital content unlocked in the app
  normally needs Apple and Google in-app purchase. The likely path is web
  checkout with purchases syncing to the app. Review the current guidelines
  before building.
- **A recipe can't be secret.** Its settings are readable in the camera menu.
  Sell the creator's name, sample photos, curated packs and early access, not
  secrecy.
- **Needs accounts** (below) for buyers to restore purchases and for sellers to
  get paid. Keep purchase records minimal and separate from the anonymous
  rating and library hashes.

## Optional accounts

Only when a feature needs them (premium recipes, reviews on the website,
managing recipes from a browser). Anonymous use stays as it is.

- **Choice:** Better Auth, self-hosted in `apps/api`, so account data stays in
  our Postgres. It covers passkeys, Sign in with Apple and Google, and email
  links. WorkOS AuthKit was considered: hosted and free at our scale, but a
  third party holding user data and aimed at enterprise single sign-on.
- Signing in claims the recipes a phone already owns, proven by their manage
  tokens.

## More cameras

- **More Fujifilm bodies:** the app has profiles for 15 X-Trans IV/V cameras,
  but the remote is only tested on the X-M5. Test the USB protocol on an
  X100VI, X-T5 or X-S20.
- **Other brands as display-only looks:** done (`packages/share/src/systems.ts`).
  Nikon, Sony, Ricoh GR, OM System, Lumix and Canon recipes can be shared as
  cards to dial in by hand.
- **Nikon on the remote:** Picture Control and Imaging Recipes over USB, through
  Nikon's documented SDK operations. This needs a test body. Give Nikon looks a
  strict schema then, and a firmware camera module next to `fuji.c`, picked by
  the USB vendor ID.
- **Sony** after that: Creative Look settings through the Camera Remote SDK.
