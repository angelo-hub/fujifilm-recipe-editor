import sharp from 'sharp'
import { LIMITS } from '@fuji/share'

export interface ProcessedImage {
  data: Buffer
  width: number
  height: number
}

/**
 * Re-encodes an upload for publishing: applies the EXIF orientation, fits it in
 * LIMITS.imageEdgeMax and writes WebP. sharp drops every piece of metadata
 * (EXIF, GPS, XMP, IPTC, the camera's serial number) unless asked to keep it,
 * so none of it reaches the public copy. Throws if the bytes aren't an image.
 */
export async function processImage(input: Buffer): Promise<ProcessedImage> {
  const { data, info } = await sharp(input, { limitInputPixels: 100_000_000, failOn: 'error' })
    .rotate()
    .resize({
      width: LIMITS.imageEdgeMax,
      height: LIMITS.imageEdgeMax,
      fit: 'inside',
      withoutEnlargement: true,
    })
    .webp({ quality: 82 })
    .toBuffer({ resolveWithObject: true })
  return { data, width: info.width, height: info.height }
}
