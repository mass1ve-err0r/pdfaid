// QPDF returns the complete decoded stream. Decode the Unicode packet before
// using the WebView's XML parser; XMP may use UTF-8, UTF-16 or UTF-32.
export function decodeXmp(bytes) {
  const starts = (...prefix) => prefix.every((byte, index) => bytes[index] === byte)
  const utf32le = starts(0xff, 0xfe, 0, 0) || starts(0x3c, 0, 0, 0)
  const utf32be = starts(0, 0, 0xfe, 0xff) || starts(0, 0, 0, 0x3c)
  if (utf32le || utf32be) {
    if (bytes.length % 4) throw new Error('Invalid UTF-32 XMP packet')
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
    const chars = []
    for (let offset = 0; offset < bytes.length; offset += 4) {
      const codePoint = view.getUint32(offset, utf32le)
      if (offset === 0 && codePoint === 0xfeff) continue
      if (codePoint > 0x10ffff || (codePoint >= 0xd800 && codePoint <= 0xdfff)) {
        throw new Error('Invalid UTF-32 character in XMP packet')
      }
      chars.push(String.fromCodePoint(codePoint))
    }
    return chars.join('')
  }
  const encoding = starts(0xff, 0xfe) || starts(0x3c, 0) ? 'utf-16le'
    : starts(0xfe, 0xff) || starts(0, 0x3c) ? 'utf-16be' : 'utf-8'
  return new TextDecoder(encoding, { fatal: true }).decode(bytes)
}

export function parseXmp(xml) {
  // XMP does not require DTDs or custom entities. Never resolve external
  // entities; keep such packets available in the source view instead.
  if (/<!DOCTYPE\b/i.test(xml)) throw new Error('DTD declarations are not supported in XMP')
  const document = new DOMParser().parseFromString(xml, 'application/xml')
  if (!document.documentElement ||
      document.documentElement.localName === 'parsererror' ||
      document.getElementsByTagNameNS('http://www.mozilla.org/newlayout/xml/parsererror.xml', 'parsererror').length ||
      document.getElementsByTagNameNS('http://www.w3.org/1999/xhtml', 'parsererror').length) {
    throw new Error('The XMP packet is not well-formed XML. Its complete source is still available.')
  }

  // Traverse the complete XML document, not a flattened set of standard RDF
  // properties. Preserve namespaces, attributes, repeated elements, arrays,
  // nested structures, comments and processing instructions.
  const relevant = node => node.nodeType !== Node.TEXT_NODE || node.nodeValue.trim() !== ''
  const rows = []
  const pending = Array.from(document.childNodes).filter(relevant).reverse()
    .map(node => ({ node, parent: -1, depth: 0 }))
  while (pending.length) {
    const { node, parent, depth } = pending.pop()
    let name = node.nodeName
    let value = node.nodeValue ?? ''
    let children = []
    if (node.nodeType === Node.ELEMENT_NODE) {
      children = Array.from(node.attributes)
      const content = Array.from(node.childNodes).filter(relevant)
      if (content.every(child => child.nodeType === Node.TEXT_NODE)) {
        value = node.textContent
      } else {
        children = children.concat(content)
      }
    } else if (node.nodeType === Node.ATTRIBUTE_NODE) {
      name = '@' + name
    } else if (node.nodeType === Node.PROCESSING_INSTRUCTION_NODE) {
      name = '?' + name
    }
    const id = rows.length
    rows.push({ id, parent, depth, name, value, hasChildren: children.length > 0 })
    for (let i = children.length - 1; i >= 0; --i) {
      pending.push({ node: children[i], parent: id, depth: depth + 1 })
    }
  }
  return rows
}
