import {
  DeleteObjectsCommand,
  GetObjectCommand,
  PutObjectCommand,
  S3Client,
} from '@aws-sdk/client-s3'
import { getSignedUrl } from '@aws-sdk/s3-request-presigner'
import type { Env } from './env.ts'

// Sample images live in Cloudflare R2, set up the way CollabSync does it:
//  - the phone PUTs straight to R2 through a presigned URL, to a staging key
//    under tmp/ that is signed for one size and content type. The bytes never
//    pass through Railway.
//  - the server then reads the staged object back (R2 ingress is free),
//    re-encodes it without any metadata (EXIF, GPS, serial numbers), and only
//    then writes the public copy under images/. Clients never write there.
//  - abandoned staging objects expire through the tmp/ lifecycle rule
//    (scripts/r2-lifecycle.sh).

export const STAGING_PREFIX = 'tmp/uploads/'
export const UPLOAD_URL_TTL_SECONDS = 15 * 60

export interface BlobStore {
  /** Presigned PUT that accepts exactly `size` bytes of `contentType` at `key`. */
  presignPut(key: string, contentType: string, size: number, expiresIn: number): Promise<string>
  /** The object's bytes, or null if it isn't there. Reads at most `maxBytes`. */
  get(key: string, maxBytes: number): Promise<Buffer | null>
  put(key: string, body: Buffer, contentType: string): Promise<void>
  delete(keys: string[]): Promise<void>
  /** Where the public reads an object from. */
  publicUrl(key: string): string
}

export class R2Store implements BlobStore {
  private readonly client: S3Client
  private readonly bucket: string
  private readonly publicBase: string

  constructor(
    bucket: string,
    publicBase: string,
    config: {
      endpoint?: string
      region: string
      accessKeyId: string
      secretAccessKey: string
      forcePathStyle: boolean
    },
  ) {
    this.bucket = bucket
    this.publicBase = publicBase
    this.client = new S3Client({
      endpoint: config.endpoint,
      region: config.region,
      credentials: { accessKeyId: config.accessKeyId, secretAccessKey: config.secretAccessKey },
      forcePathStyle: config.forcePathStyle,
      // Only send checksums when an operation requires them (Cloudflare's R2 setting for SDK v3).
      // Otherwise presigned PUTs carry a CRC32 of the empty presign-time body and every upload fails.
      requestChecksumCalculation: 'WHEN_REQUIRED',
      responseChecksumValidation: 'WHEN_REQUIRED',
    })
  }

  static fromEnv(env: Env): R2Store | null {
    const { S3_BUCKET, S3_ACCESS_KEY_ID, S3_SECRET_ACCESS_KEY, S3_PUBLIC_URL } = env
    if (!S3_BUCKET) return null
    if (!S3_ACCESS_KEY_ID || !S3_SECRET_ACCESS_KEY || !S3_PUBLIC_URL) {
      throw new Error(
        'S3_BUCKET is set, so S3_ACCESS_KEY_ID, S3_SECRET_ACCESS_KEY and S3_PUBLIC_URL must be too',
      )
    }
    return new R2Store(S3_BUCKET, S3_PUBLIC_URL, {
      endpoint: env.S3_ENDPOINT,
      region: env.S3_REGION,
      accessKeyId: S3_ACCESS_KEY_ID,
      secretAccessKey: S3_SECRET_ACCESS_KEY,
      forcePathStyle: env.S3_FORCE_PATH_STYLE,
    })
  }

  presignPut(key: string, contentType: string, size: number, expiresIn: number): Promise<string> {
    // Content-Length and Content-Type are signed, so the URL takes exactly this file.
    return getSignedUrl(
      this.client,
      new PutObjectCommand({
        Bucket: this.bucket,
        Key: key,
        ContentType: contentType,
        ContentLength: size,
      }),
      { expiresIn, signableHeaders: new Set(['content-type', 'content-length']) },
    )
  }

  async get(key: string, maxBytes: number): Promise<Buffer | null> {
    try {
      const res = await this.client.send(new GetObjectCommand({ Bucket: this.bucket, Key: key }))
      if (!res.Body) return null
      if (res.ContentLength !== undefined && res.ContentLength > maxBytes) return null
      const bytes = await res.Body.transformToByteArray()
      return bytes.length > maxBytes ? null : Buffer.from(bytes)
    } catch (err) {
      if ((err as { name?: string }).name === 'NoSuchKey') return null
      throw err
    }
  }

  async put(key: string, body: Buffer, contentType: string): Promise<void> {
    await this.client.send(
      new PutObjectCommand({
        Bucket: this.bucket,
        Key: key,
        Body: body,
        ContentType: contentType,
        // Keys are never reused (a new image gets a new id), so the copy can be cached forever.
        CacheControl: 'public, max-age=31536000, immutable',
      }),
    )
  }

  /**
   * Deletes the keys. DeleteObjects reports per-object failures in `Errors`
   * without failing the request, so those are checked and thrown. A key that is
   * already gone counts as deleted.
   */
  async delete(keys: string[]): Promise<void> {
    const failed: string[] = []
    for (let i = 0; i < keys.length; i += 1000) {
      const batch = keys.slice(i, i + 1000)
      const res = await this.client.send(
        new DeleteObjectsCommand({
          Bucket: this.bucket,
          Delete: { Objects: batch.map((Key) => ({ Key })), Quiet: true },
        }),
      )
      for (const e of res.Errors ?? []) if (e.Code !== 'NoSuchKey' && e.Key) failed.push(e.Key)
    }
    if (failed.length) {
      throw new Error(
        `bucket refused to delete ${failed.length} object(s): ${failed.slice(0, 5).join(', ')}`,
      )
    }
  }

  publicUrl(key: string): string {
    return `${this.publicBase.replace(/\/+$/, '')}/${key}`
  }
}
