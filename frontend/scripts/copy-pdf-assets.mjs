import { cp, mkdir, rm } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'
import { resolve } from 'node:path'

const root = fileURLToPath(new URL('../', import.meta.url))
const source = resolve(root, 'node_modules/pdfjs-dist')
const destination = resolve(root, 'public/pdfjs')

await rm(destination, { recursive: true, force: true })
await mkdir(destination, { recursive: true })

for (const name of ['cmaps', 'standard_fonts', 'wasm', 'iccs', 'LICENSE']) {
  await cp(resolve(source, name), resolve(destination, name), { recursive: true })
}
