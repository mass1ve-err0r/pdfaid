import { getDocument, GlobalWorkerOptions } from 'pdfjs-dist/legacy/build/pdf.mjs'
import workerUrl from 'pdfjs-dist/legacy/build/pdf.worker.min.mjs?url'

// The normal browser build uses a dedicated worker. WebViews loading a
// Saucer custom scheme use the bundled worker module directly: native
// custom-scheme Worker support differs between WKWebView and WebView2.
GlobalWorkerOptions.workerSrc = workerUrl

export async function preparePdfRenderer() {
  if (!['http:', 'https:'].includes(window.location.protocol) && !globalThis.pdfjsWorker) {
    globalThis.pdfjsWorker = await import('pdfjs-dist/legacy/build/pdf.worker.mjs')
  }
}

export function loadPdf(data, password) {
  const assets = new URL('./pdfjs/', document.baseURI).href
  return getDocument({
    data,
    password,
    cMapUrl: assets + 'cmaps/',
    cMapPacked: true,
    standardFontDataUrl: assets + 'standard_fonts/',
    wasmUrl: assets + 'wasm/',
    iccUrl: assets + 'iccs/',
    isEvalSupported: false,
    useWorkerFetch: false,
    // Render PDFs, but never execute document JavaScript or open annotations.
    enableXfa: false,
  })
}

export const MAX_PDF_SIZE = 256 * 1024 * 1024

const CHUNK = 256 * 1024
const digits = '0123456789abcdef'

export function toHex(bytes) {
  const chars = new Array(bytes.length)
  for (let i = 0; i < bytes.length; i++) {
    chars[i] = digits[bytes[i] >> 4] + digits[bytes[i] & 15]
  }
  return chars.join('')
}

export function fromHex(hex) {
  const bytes = new Uint8Array(hex.length / 2)
  for (let i = 0; i < bytes.length; i++) bytes[i] = Number.parseInt(hex.slice(i * 2, i * 2 + 2), 16)
  return bytes
}

function native() {
  const bridge = window.saucer?.exposed
  if (!bridge) throw new Error('The native PDF backend is available in the Saucer application.')
  return bridge
}

export async function pickNativeDocument() {
  const result = await native().pickDocument()
  if (!result.size) return null
  return { name: result.filename, size: result.size, type: 'application/pdf', native: true }
}

export async function readNativeDocument(size, onProgress) {
  const data = new Uint8Array(size)
  for (let offset = 0; offset < size; offset += CHUNK) {
    const length = Math.min(CHUNK, size - offset)
    const bytes = fromHex(await native().readDocument(offset, length))
    if (bytes.length !== length) throw new Error('Incomplete PDF read')
    data.set(bytes, offset)
    onProgress(Math.round((offset + length) / size * 100))
  }
  return data
}

export async function inspectPdf(file, password, onProgress) {
  const bridge = native()
  if (file.native) return bridge.finishDocument(password)
  await bridge.beginDocument(file.size)
  try {
    for (let offset = 0; offset < file.size; offset += CHUNK) {
      const bytes = new Uint8Array(await file.slice(offset, offset + CHUNK).arrayBuffer())
      await bridge.appendDocument(toHex(bytes))
      onProgress(Math.round(Math.min(offset + bytes.length, file.size) / file.size * 100))
    }
    return await bridge.finishDocument(password)
  } catch (error) {
    await bridge.closeDocument().catch(() => {})
    throw error
  }
}

export async function closeNativeDocument() {
  if (window.saucer?.exposed) await native().closeDocument()
}

export const readXmpMetadata = async () => fromHex(await native().readXmp())

export const getAttachmentPreview = (id) => native().previewAttachment(id)
export const extractAttachment = (id, filename) => native().extractAttachment(id, filename)

export function decodeText(bytes) {
  // Display only; extraction always preserves attachment bytes.
  if (bytes[0] === 0xff && bytes[1] === 0xfe) return new TextDecoder('utf-16le').decode(bytes)
  if (bytes[0] === 0xfe && bytes[1] === 0xff) return new TextDecoder('utf-16be').decode(bytes)
  return new TextDecoder('utf-8').decode(bytes)
}
