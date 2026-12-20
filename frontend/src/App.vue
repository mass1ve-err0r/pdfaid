<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, shallowRef } from 'vue'
import PdfPage from './components/PdfPage.vue'
import XmpInspector from './components/XmpInspector.vue'
import {
  MAX_PDF_SIZE, preparePdfRenderer, loadPdf, inspectPdf, closeNativeDocument,
  getAttachmentPreview, extractAttachment, fromHex, decodeText,
  pickNativeDocument, readNativeDocument
} from './pdf.js'

const input = ref(null)
const viewer = ref(null)
const workspace = ref(null)
const workspaceWidth = ref(window.innerWidth)
const leftWidth = ref(144)
const rightWidth = ref(320)
const showPages = ref(true)
const showDetails = ref(true)
const detailsTab = ref('attachments')
const xmpOpen = ref(false)
const draggingSide = ref('')
const pageSizes = shallowRef([])
const saveName = ref('')
const exportNotice = ref('')
const exportFailed = ref(false)
const pdf = shallowRef(null)
const currentFile = shallowRef(null)
const documentInfo = ref(null)
const page = ref(1)
const pageInput = ref('1')
const zoom = ref(1)
const fit = ref(true)
const rotation = ref(0)
const availableWidth = ref(600)
const selectedId = ref(null)
const attachmentFilter = ref('')
const preview = ref(null)
const busy = ref(false)
const extracting = ref(false)
const previewing = ref(false)
const dragDepth = ref(0)
const status = ref('')
const openError = ref('')
const attachmentError = ref('')
const pendingPasswordFile = shallowRef(null)
const password = ref('')
let loadingTask = null
let resizeObserver = null
let previewToken = 0
let scrollFrame = 0
let resizeDrag = null
let anchorGeneration = 0

const pageCount = computed(() => pdf.value?.numPages || 0)
const attachments = computed(() => documentInfo.value?.attachments || [])
const selected = computed(() => attachments.value.find(item => item.id === selectedId.value))
const shownAttachments = computed(() => {
  const keyword = attachmentFilter.value.trim().toLowerCase()
  if (!keyword) return attachments.value
  return attachments.value.filter(item =>
    [item.filename, item.description, item.mime, item.relationship].some(value =>
      (value || '').toLowerCase().includes(keyword)))
})
const canPreview = computed(() => selected.value?.extractable &&
  (/\.(txt|csv|json|log|md|ini|yaml|yml)$/i.test(selected.value.filename) ||
   /^(text\/|application\/json)/i.test(selected.value.mime)))
const separatorWidth = 8
const centerMin = computed(() => Math.min(280, workspaceWidth.value * 0.38))
const leftMin = computed(() => Math.min(108, workspaceWidth.value * 0.24))
const rightMin = computed(() => Math.min(220, workspaceWidth.value * 0.33))
const splitterSpace = computed(() =>
  (Number(showPages.value) + Number(showDetails.value)) * separatorWidth)
const leftPanelWidth = computed(() => showPages.value
  ? Math.max(leftMin.value, Math.min(leftWidth.value, 360,
    workspaceWidth.value - centerMin.value - (showDetails.value ? rightMin.value : 0) - splitterSpace.value))
  : 0)
const rightPanelWidth = computed(() => showDetails.value
  ? Math.max(rightMin.value, Math.min(rightWidth.value,
    workspaceWidth.value - leftPanelWidth.value - centerMin.value - splitterSpace.value))
  : 0)
const workspaceColumns = computed(() => [
  ...(showPages.value ? [leftPanelWidth.value + 'px', separatorWidth + 'px'] : []),
  'minmax(0, 1fr)',
  ...(showDetails.value ? [separatorWidth + 'px', rightPanelWidth.value + 'px'] : [])
].join(' '))
const thumbnailWidth = computed(() => Math.max(64, Math.min(256, leftPanelWidth.value - 46)))

const pageLayouts = computed(() => pageSizes.value.map((size, index) => {
  const sideways = rotation.value % 180 !== 0
  const width = sideways ? size.height : size.width
  const height = sideways ? size.width : size.height
  const scale = fit.value ? Math.max(0.05, Math.min(availableWidth.value / width, 4)) : zoom.value
  return { number: index + 1, scale, width: width * scale, height: height * scale }
}))
const zoomDisplay = computed(() => Math.round((pageLayouts.value[page.value - 1]?.scale || zoom.value) * 100))
const locked = computed(() => busy.value || extracting.value || previewing.value)

const metadataKeys = [
  ['Title', 'Title'], ['Author', 'Author'], ['Subject', 'Subject'],
  ['Keywords', 'Keywords'], ['Creator', 'Creator'], ['Producer', 'Producer'],
  ['CreationDate', 'Created'], ['ModDate', 'Modified'], ['Trapped', 'Trapped']
]

const documentProperties = computed(() => {
  if (!currentFile.value) return []
  const info = documentInfo.value
  return [
    ['Filename', currentFile.value.name],
    ['File size', formatSize(currentFile.value.size)],
    ['PDF version', info?.pdfVersion || 'Not available'],
    ['Pages', pageCount.value],
    ['Encrypted', typeof info?.encrypted === 'boolean' ? (info.encrypted ? 'Yes' : 'No') : 'Not available'],
    ['Linearized', typeof info?.linearized === 'boolean' ? (info.linearized ? 'Yes' : 'No') : 'Not available'],
    ['XMP metadata', typeof info?.hasXmp === 'boolean' ? (info.hasXmp ? 'Present' : 'Not present') : 'Not available']
  ]
})

const metadataFields = computed(() => {
  const values = documentInfo.value?.metadata || []
  const fields = new Map(values.map(item => [item.key, item.value]))
  const rows = metadataKeys.filter(([key]) => fields.has(key))
    .map(([key, label]) => ({ key, label, value: fields.get(key) }))
  for (const [key, value] of fields) {
    if (!metadataKeys.some(([standard]) => standard === key)) rows.push({ key, label: key, value })
  }
  return rows
})

function toggleSidebar(side) {
  if (draggingSide.value === side) {
    resizeDrag = null
    draggingSide.value = ''
  }
  if (side === 'left') showPages.value = !showPages.value
  else showDetails.value = !showDetails.value
}

function navigateDetailsTabs(event) {
  if (!['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(event.key)) return
  event.preventDefault()
  event.stopPropagation()
  detailsTab.value = event.key === 'Home' ? 'attachments' : event.key === 'End' ? 'metadata' :
    detailsTab.value === 'attachments' ? 'metadata' : 'attachments'
  nextTick(() => document.getElementById('tab-' + detailsTab.value)?.focus())
}

function message(error) { return error?.message || String(error) }

function formatSize(bytes) {
  if (bytes < 0 || bytes === undefined) return 'Not specified'
  if (bytes < 1024) return `${bytes} B`
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`
  return `${(bytes / 1024 / 1024).toFixed(1)} MB`
}

function extension(name) {
  const match = name.match(/\.([^./\\]+)$/)
  return match ? match[1].slice(0, 5).toUpperCase() : 'FILE'
}

function pageElement(number) {
  return viewer.value?.querySelector(`[data-page="${number}"]`)
}

function goTo(number) {
  if (!pdf.value) return
  const target = Number.parseInt(number, 10)
  if (Number.isFinite(target)) page.value = Math.max(1, Math.min(pageCount.value, target))
  pageInput.value = String(page.value)
  const element = pageElement(page.value)
  if (element && viewer.value) {
    const top = viewer.value.scrollTop + element.getBoundingClientRect().top -
      viewer.value.getBoundingClientRect().top - 16
    viewer.value.scrollTo({ top: Math.max(0, top) })
  }
}

// Keep the page indicator in sync with ordinary continuous scrolling.
function syncCurrentPage() {
  scrollFrame = 0
  const container = viewer.value
  if (!container || !pdf.value) return
  const pages = container.querySelectorAll('.document-page')
  if (!pages.length) return
  const viewport = container.getBoundingClientRect()
  // Pick the first page at the top of the viewport, ignoring a small gutter.
  let low = 0
  let high = pages.length - 1
  const line = viewport.top + Math.min(72, viewport.height / 4)
  while (low < high) {
    const middle = Math.floor((low + high) / 2)
    if (pages[middle].getBoundingClientRect().bottom <= line) low = middle + 1
    else high = middle
  }
  if (container.scrollHeight > container.clientHeight + 1 &&
      container.scrollTop + container.clientHeight >= container.scrollHeight - 2) {
    low = pages.length - 1
  }
  const number = Number(pages[low].dataset.page)
  if (number !== page.value) {
    page.value = number
    pageInput.value = String(number)
  }
}

function onViewerScroll() {
  if (!scrollFrame) scrollFrame = requestAnimationFrame(syncCurrentPage)
}

// Preserve the visible position in the active page on zoom, rotation and
// sidebar resizing. Layout placeholders keep every page's offset stable.
function preserveAnchor(update) {
  const number = page.value
  const element = pageElement(number)
  const container = viewer.value
  const token = ++anchorGeneration
  const offset = element && container
    ? (container.getBoundingClientRect().top + 16 - element.getBoundingClientRect().top) /
      Math.max(1, element.getBoundingClientRect().height)
    : 0
  update()
  if (!element || !container) return
  nextTick(() => {
    if (anchorGeneration !== token || viewer.value !== container) return
    const next = pageElement(number)
    if (!next) return
    const top = container.scrollTop + next.getBoundingClientRect().top -
      container.getBoundingClientRect().top - 16 + offset * next.getBoundingClientRect().height
    container.scrollTop = Math.max(0, top)
  })
}

function changeZoom(factor) {
  const previous = pageLayouts.value[page.value - 1]?.scale || zoom.value
  preserveAnchor(() => {
    zoom.value = Math.max(0.15, Math.min(4, previous * factor))
    fit.value = false
  })
}

function fitWidth() {
  preserveAnchor(() => { fit.value = true })
}

function rotateClockwise() {
  preserveAnchor(() => { rotation.value = (rotation.value + 90) % 360 })
}

function measure() {
  if (workspace.value) workspaceWidth.value = workspace.value.clientWidth
  if (!viewer.value) return
  const width = Math.max(80, viewer.value.clientWidth - 48)
  if (width !== availableWidth.value) preserveAnchor(() => { availableWidth.value = width })
}

function setPanelWidth(side, width) {
  if (side === 'left') {
    leftWidth.value = Math.max(leftMin.value, Math.min(width, 360,
      workspaceWidth.value - rightPanelWidth.value - centerMin.value - splitterSpace.value))
  } else {
    rightWidth.value = Math.max(rightMin.value, Math.min(width,
      workspaceWidth.value - leftPanelWidth.value - centerMin.value - splitterSpace.value))
  }
}

function startResize(event, side) {
  if (event.button !== 0) return
  event.preventDefault()
  const width = side === 'left' ? leftPanelWidth.value : rightPanelWidth.value
  resizeDrag = { side, startX: event.clientX, width, pointerId: event.pointerId }
  draggingSide.value = side
  event.currentTarget.setPointerCapture(event.pointerId)
}

function moveResize(event) {
  if (!resizeDrag || event.pointerId !== resizeDrag.pointerId) return
  const delta = event.clientX - resizeDrag.startX
  setPanelWidth(resizeDrag.side, resizeDrag.width + (resizeDrag.side === 'left' ? delta : -delta))
}

function endResize(event) {
  if (!resizeDrag || event.pointerId !== resizeDrag.pointerId) return
  resizeDrag = null
  draggingSide.value = ''
}

function resizeByKey(event, side) {
  if (!['ArrowLeft', 'ArrowRight'].includes(event.key)) return
  event.preventDefault()
  event.stopPropagation()
  const delta = event.key === 'ArrowRight' ? 16 : -16
  const width = side === 'left' ? leftPanelWidth.value : rightPanelWidth.value
  setPanelWidth(side, width + (side === 'left' ? delta : -delta))
}

async function measurePages(doc) {
  // PDF.js page proxies are cheap compared with canvases. Establish exact
  // dimensions before mounting the continuous page stack; rasterize lazily.
  const sizes = []
  for (let first = 1; first <= doc.numPages; first += 12) {
    const batch = await Promise.all(Array.from(
      { length: Math.min(12, doc.numPages - first + 1) },
      async (_, index) => {
        try {
          const viewport = (await doc.getPage(first + index)).getViewport({ scale: 1 })
          return { width: viewport.width, height: viewport.height }
        } catch {
          return { width: 612, height: 792 }
        }
      }))
    sizes.push(...batch)
  }
  return sizes
}

async function openPicker() {
  if (locked.value || pendingPasswordFile.value) return
  // Use native open dialogs when running inside Saucer. A regular browser
  // (including Vite development) can still use the standard file input.
  if (!window.saucer?.exposed) {
    input.value?.click()
    return
  }
  let file
  busy.value = true
  openError.value = ''
  try {
    file = await pickNativeDocument()
  } catch (error) {
    openError.value = message(error)
  } finally {
    busy.value = false
  }
  if (file) await openFile(file)
}

function handleInput(event) {
  const file = event.target.files?.[0]
  event.target.value = ''
  if (file) openFile(file)
}

function dragEnter(event) {
  if (!xmpOpen.value && event.dataTransfer?.types.includes('Files')) dragDepth.value++
}

function dragLeave() { dragDepth.value = Math.max(0, dragDepth.value - 1) }

function drop(event) {
  dragDepth.value = 0
  if (locked.value || pendingPasswordFile.value || xmpOpen.value) return
  const file = event.dataTransfer?.files?.[0]
  if (file) openFile(file)
}

async function clearDocument(resetNative = true) {
  xmpOpen.value = false
  previewToken++
  preview.value = null
  selectedId.value = null
  documentInfo.value = null
  currentFile.value = null
  pdf.value = null
  attachmentFilter.value = ''
  attachmentError.value = ''
  pageSizes.value = []
  exportNotice.value = ''
  exportFailed.value = false
  saveName.value = ''
  anchorGeneration++
  await nextTick()
  if (loadingTask) {
    const task = loadingTask
    loadingTask = null
    await task.destroy().catch(() => {})
  }
  if (resetNative) await closeNativeDocument().catch(() => {})
}

async function openFile(file, suppliedPassword = '') {
  if (locked.value) return
  pendingPasswordFile.value = null
  password.value = ''
  openError.value = ''
  status.value = ''
  if (!file.size || file.size > MAX_PDF_SIZE) {
    openError.value = 'Select a non-empty PDF no larger than 256 MiB.'
    return
  }
  if (!/\.pdf$/i.test(file.name) && file.type !== 'application/pdf') {
    openError.value = 'Select a PDF document.'
    return
  }

  busy.value = true
  try {
    await clearDocument(!file.native)
    status.value = 'Opening PDF…'
    const bytes = file.native
      ? await readNativeDocument(file.size, percent => { status.value = `Reading PDF · ${percent}%` })
      : new Uint8Array(await file.arrayBuffer())
    await preparePdfRenderer()
    loadingTask = loadPdf(bytes, suppliedPassword)
    const doc = await loadingTask.promise
    status.value = 'Preparing pages…'
    pageSizes.value = await measurePages(doc)
    pdf.value = doc
    currentFile.value = file
    page.value = 1
    pageInput.value = '1'
    rotation.value = 0
    zoom.value = 1
    fit.value = true

    await nextTick()
    if (viewer.value) viewer.value.scrollTo({ top: 0, left: 0 })
    measure()

    status.value = 'Sending PDF to native attachment catalog…'
    try {
      documentInfo.value = await inspectPdf(file, suppliedPassword, percent => {
        status.value = `Preparing attachment catalog · ${percent}%`
      })
      status.value = `${doc.numPages} page${doc.numPages === 1 ? '' : 's'} · ${attachments.value.length} attachment${attachments.value.length === 1 ? '' : 's'}`
    } catch (error) {
      attachmentError.value = message(error)
      status.value = 'PDF pages are available; attachment inspection failed.'
    }
  } catch (error) {
    if (loadingTask) {
      await loadingTask.destroy().catch(() => {})
      loadingTask = null
    }
    if (error?.name === 'PasswordException') {
      pendingPasswordFile.value = file
      if (suppliedPassword) openError.value = 'Incorrect password. Try again.'
    } else {
      openError.value = message(error)
      await closeNativeDocument().catch(() => {})
    }
    status.value = ''
  } finally {
    busy.value = false
  }
}

function submitPassword() {
  const file = pendingPasswordFile.value
  if (file) openFile(file, password.value)
}

async function cancelPassword() {
  const closeNative = pendingPasswordFile.value?.native
  busy.value = true
  try {
    if (closeNative) await closeNativeDocument().catch(() => {})
    pendingPasswordFile.value = null
    password.value = ''
    openError.value = ''
  } finally {
    busy.value = false
  }
}

async function closeCurrent() {
  if (locked.value) return
  busy.value = true
  try {
    await clearDocument()
    openError.value = ''
    status.value = ''
  } finally {
    busy.value = false
  }
}

function selectAttachment(item) {
  previewToken++
  selectedId.value = item.id
  preview.value = null
  saveName.value = item.filename.split(/[\\/]/).pop() || ''
  exportNotice.value = ''
  exportFailed.value = false
}

async function previewSelected() {
  if (!selected.value || !canPreview.value || locked.value) return
  const token = ++previewToken
  const id = selected.value.id
  previewing.value = true
  preview.value = null
  try {
    const result = await getAttachmentPreview(id)
    if (previewToken === token) preview.value = {
      text: decodeText(fromHex(result.hex)),
      sizeBytes: result.sizeBytes
    }
  } catch (error) {
    if (previewToken === token) preview.value = { error: message(error) }
  } finally {
    previewing.value = false
  }
}

async function exportSelected() {
  if (!selected.value?.extractable || locked.value) return
  extracting.value = true
  exportNotice.value = ''
  exportFailed.value = false
  try {
    const path = await extractAttachment(selected.value.id, saveName.value.trim())
    exportNotice.value = path ? `Extracted to ${path}` : 'Extraction cancelled.'
  } catch (error) {
    exportFailed.value = true
    exportNotice.value = `Extraction failed: ${message(error)}`
  } finally {
    extracting.value = false
  }
}

function onKeydown(event) {
  if (xmpOpen.value) return
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'o') {
    event.preventDefault()
    openPicker()
    return
  }
  if (['INPUT', 'TEXTAREA', 'SELECT', 'BUTTON'].includes(event.target?.tagName) ||
      pendingPasswordFile.value || !pdf.value) return
  if (event.key === 'ArrowLeft') { event.preventDefault(); goTo(page.value - 1) }
  if (event.key === 'ArrowRight') { event.preventDefault(); goTo(page.value + 1) }
}

onMounted(() => {
  resizeObserver = new ResizeObserver(measure)
  if (viewer.value) resizeObserver.observe(viewer.value)
  if (workspace.value) resizeObserver.observe(workspace.value)
  window.addEventListener('keydown', onKeydown)
  measure()
})

onBeforeUnmount(() => {
  resizeObserver?.disconnect()
  if (scrollFrame) cancelAnimationFrame(scrollFrame)
  window.removeEventListener('keydown', onKeydown)
  loadingTask?.destroy().catch(() => {})
})
</script>

<template>
  <div class="app" @dragenter.prevent="dragEnter" @dragleave.prevent="dragLeave"
       @dragover.prevent @drop.prevent="drop">
    <input ref="input" type="file" accept=".pdf,application/pdf" hidden @change="handleInput">

    <header class="topbar">
      <div class="document-title">
        <span v-if="currentFile" :title="currentFile.name">{{ currentFile.name }}</span>
        <span v-else class="muted">No document open</span>
        <small v-if="openError && !pendingPasswordFile" class="error" role="alert" :title="openError">{{ openError }}</small>
        <small v-else-if="busy && status" role="status" :title="status">{{ status }}</small>
        <small v-else-if="currentFile">{{ formatSize(currentFile.size) }}<template v-if="documentInfo"> · PDF {{ documentInfo.pdfVersion }}</template></small>
      </div>
      <div class="top-actions">
        <div class="layout-controls" role="group" aria-label="Toggle sidebars">
          <button class="sidebar-toggle" :class="{ active: showPages }" type="button"
                  aria-label="Toggle pages sidebar" :aria-pressed="showPages"
                  :title="showPages ? 'Hide pages sidebar' : 'Show pages sidebar'" @click="toggleSidebar('left')">
            <span class="sidebar-icon left" aria-hidden="true" />
          </button>
          <button class="sidebar-toggle" :class="{ active: showDetails }" type="button"
                  aria-label="Toggle details sidebar" :aria-pressed="showDetails"
                  :title="showDetails ? 'Hide details sidebar' : 'Show details sidebar'" @click="toggleSidebar('right')">
            <span class="sidebar-icon right" aria-hidden="true" />
          </button>
        </div>
        <span class="top-divider" aria-hidden="true" />
        <button v-if="currentFile" class="button subtle" :disabled="locked" @click="closeCurrent">Close</button>
        <button class="button primary" :disabled="locked || !!pendingPasswordFile" @click="openPicker">
          <span aria-hidden="true">＋</span> Open PDF
        </button>
      </div>
    </header>

    <div ref="workspace" class="workspace" :class="{ resizing: !!draggingSide }" :style="{ gridTemplateColumns: workspaceColumns }">
      <aside v-if="showPages" class="pages-panel" aria-label="PDF pages">
        <div class="panel-heading">
          <h2>Pages</h2><span v-if="pdf">{{ pageCount }}</span>
        </div>
        <div v-if="pdf" class="page-list">
          <button v-for="number in pageCount" :key="number" class="thumb-button"
                  :class="{ active: number === page }" :aria-current="number === page ? 'page' : undefined"
                  @click="goTo(number)">
            <PdfPage :pdf="pdf" :number="number" :thumbnail="true" :available-width="thumbnailWidth" :rotation="rotation" />
            <span>{{ number }}</span>
          </button>
        </div>
        <div v-else class="empty-sidebar">Open a PDF to browse its pages.</div>
      </aside>

      <div v-if="showPages" class="splitter" :class="{ dragging: draggingSide === 'left' }"
           role="separator" aria-label="Resize pages panel" aria-orientation="vertical" tabindex="0"
           :aria-valuenow="Math.round(leftPanelWidth)" @pointerdown="startResize($event, 'left')"
           @pointermove="moveResize" @pointerup="endResize" @pointercancel="endResize"
           @lostpointercapture="endResize" @keydown="resizeByKey($event, 'left')" />
      <section class="viewer-panel" aria-label="PDF document">
        <div class="toolbar">
          <div class="toolbar-group">
            <button class="tool" aria-label="Previous page" title="Previous page" :disabled="!pdf || page <= 1" @click="goTo(page - 1)">‹</button>
            <input v-model="pageInput" class="page-number" aria-label="Page number" inputmode="numeric" :disabled="!pdf"
                   @change="goTo(pageInput)" @keydown.enter.prevent="goTo(pageInput)">
            <span class="muted page-total">/ {{ pageCount || '–' }}</span>
            <button class="tool" aria-label="Next page" title="Next page" :disabled="!pdf || page >= pageCount" @click="goTo(page + 1)">›</button>
          </div>
          <div class="toolbar-divider" />
          <div class="toolbar-group">
            <button class="tool" aria-label="Zoom out" :disabled="!pdf" @click="changeZoom(0.8)">−</button>
            <span class="zoom-value">{{ pdf ? zoomDisplay + '%' : '–' }}</span>
            <button class="tool" aria-label="Zoom in" :disabled="!pdf" @click="changeZoom(1.25)">＋</button>
          </div>
          <div class="toolbar-divider" />
          <button class="tool fit-button" :class="{ pressed: fit && pdf }" :disabled="!pdf" @click="fitWidth">Fit width</button>
          <button class="tool rotate-button" :disabled="!pdf" aria-label="Rotate clockwise" title="Rotate clockwise" @click="rotateClockwise">↻ <span>Rotate</span></button>
        </div>

        <div ref="viewer" class="viewer" :class="{ 'has-document': !!pdf }"
             tabindex="0" aria-label="Scrollable PDF pages" @scroll.passive="onViewerScroll">
          <div v-if="pdf" class="page-stage">
            <section v-for="layout in pageLayouts" :key="layout.number" class="document-page"
                     :data-page="layout.number" :aria-label="'Page ' + layout.number"
                     :style="{ width: layout.width + 'px', height: layout.height + 'px' }">
              <PdfPage :pdf="pdf" :number="layout.number" :zoom="layout.scale"
                       :rotation="rotation" lazy :observer-root="viewer" />
            </section>
          </div>
          <div v-else class="empty-view">
            <div class="empty-document-icon" aria-hidden="true"><span>PDF</span></div>
            <h1>Open a PDF</h1>
            <p>Drop a document here or choose a PDF to view its pages and embedded attachments.</p>
            <button class="button primary" :disabled="locked || !!pendingPasswordFile" @click="openPicker">Choose PDF</button>
            <p v-if="busy" class="status-text" role="status">{{ status }}</p>
          </div>
        </div>
      </section>

      <div v-if="showDetails" class="splitter" :class="{ dragging: draggingSide === 'right' }"
           role="separator" aria-label="Resize details panel" aria-orientation="vertical" tabindex="0"
           :aria-valuenow="Math.round(rightPanelWidth)" @pointerdown="startResize($event, 'right')"
           @pointermove="moveResize" @pointerup="endResize" @pointercancel="endResize"
           @lostpointercapture="endResize" @keydown="resizeByKey($event, 'right')" />
      <aside v-if="showDetails" class="attachments-panel" aria-label="Document details">
        <div class="panel-heading">
          <h2>Details</h2>
        </div>
        <div class="details-tabs" role="tablist" aria-label="Document detail views" @keydown="navigateDetailsTabs">
          <button id="tab-attachments" role="tab" class="details-tab" type="button"
                  :aria-selected="detailsTab === 'attachments'" :tabindex="detailsTab === 'attachments' ? 0 : -1"
                  aria-controls="panel-attachments" @click="detailsTab = 'attachments'">
            Attachments <span v-if="documentInfo" class="tab-count">{{ attachments.length }}</span>
          </button>
          <button id="tab-metadata" role="tab" class="details-tab" type="button"
                  :aria-selected="detailsTab === 'metadata'" :tabindex="detailsTab === 'metadata' ? 0 : -1"
                  aria-controls="panel-metadata" @click="detailsTab = 'metadata'">Metadata</button>
        </div>

        <section v-show="detailsTab === 'attachments'" id="panel-attachments" role="tabpanel"
                 aria-labelledby="tab-attachments" class="details-body">
        <div v-if="attachmentError" class="panel-message error" role="alert">
          <strong>Could not inspect attachments</strong>
          <p>{{ attachmentError }}</p>
        </div>
        <div v-else-if="busy" class="empty-sidebar">Inspecting document…</div>
        <div v-else-if="!documentInfo" class="empty-sidebar">Embedded files will appear here.</div>
        <div v-else-if="!attachments.length" class="panel-message">
          <strong>No attachments</strong>
          <p>This PDF has no embedded file attachments.</p>
        </div>
        <template v-else>
          <div v-if="attachments.length > 3" class="filter-wrap">
            <input v-model="attachmentFilter" class="filter-input" placeholder="Filter attachments…" aria-label="Filter attachments">
          </div>
          <div class="attachment-list">
            <button v-for="item in shownAttachments" :key="item.id" class="attachment-row"
                    :class="{ active: item.id === selectedId }" :aria-pressed="item.id === selectedId"
                    :disabled="extracting || previewing" @click="selectAttachment(item)">
              <span class="file-icon">{{ extension(item.filename) }}</span>
              <span class="attachment-name">
                <strong :title="item.filename">{{ item.filename }}</strong>
                <small>{{ item.origin }}</small>
              </span>
              <small v-if="item.sizeBytes >= 0" class="file-size">{{ formatSize(item.sizeBytes) }}</small>
            </button>
            <div v-if="!shownAttachments.length" class="empty-sidebar">No matching attachments.</div>
          </div>
          <div v-if="selected" class="attachment-details">
            <div class="detail-title">
              <strong>{{ selected.filename }}</strong>
              <small v-if="selected.description">{{ selected.description }}</small>
            </div>
            <dl class="detail-grid">
              <dt>Location</dt><dd>{{ selected.origin }}</dd>
              <dt>Content type</dt><dd>{{ selected.mime || 'Not specified' }}</dd>
              <dt>Declared size</dt><dd>{{ formatSize(selected.sizeBytes) }}</dd>
              <dt>Relationship</dt><dd>{{ selected.relationship || 'Not specified' }}</dd>
            </dl>
            <p v-if="!selected.extractable" class="error">This file specification has no readable embedded stream.</p>
            <label v-if="selected.extractable" class="save-field">
              Save as
              <input v-model="saveName" class="filter-input" :disabled="locked" placeholder="Original filename">
            </label>
            <div class="detail-actions">
              <button v-if="canPreview" class="button secondary" :disabled="locked" @click="previewSelected">
                {{ previewing ? 'Loading…' : 'Preview' }}
              </button>
              <button class="button primary" :disabled="locked || !selected.extractable" @click="exportSelected">
                {{ extracting ? 'Extracting…' : 'Extract file' }}
              </button>
            </div>
            <p v-if="exportNotice" class="export-notice" :class="{ error: exportFailed }"
               :role="exportFailed ? 'alert' : 'status'">{{ exportNotice }}</p>
            <div v-if="preview" class="attachment-preview">
              <div v-if="preview.error" class="error">{{ preview.error }}</div>
              <template v-else>
                <div class="preview-heading">
                  <span>Text preview</span>
                  <small>{{ formatSize(preview.sizeBytes) }}</small>
                </div>
                <pre>{{ preview.text }}</pre>
              </template>
            </div>
          </div>
          <div v-else class="selection-hint">Select an attachment to inspect or extract it.</div>
        </template>
        </section>

        <section v-show="detailsTab === 'metadata'" id="panel-metadata" role="tabpanel"
                 aria-labelledby="tab-metadata" class="metadata-body" tabindex="0">
          <div v-if="!currentFile" class="empty-sidebar">Open a PDF to inspect its metadata.</div>
          <template v-else>
            <div class="metadata-card">
              <h3>Document</h3>
              <dl class="metadata-grid">
                <template v-for="([label, value]) in documentProperties" :key="label">
                  <dt>{{ label }}</dt><dd>{{ value }}</dd>
                </template>
              </dl>
              <div v-if="documentInfo?.hasXmp" class="metadata-card-action">
                <button class="button secondary" type="button" :disabled="locked"
                        @click="xmpOpen = true">Browse XMP metadata</button>
              </div>
            </div>
            <div class="metadata-card">
              <h3>PDF information</h3>
              <p v-if="busy" class="metadata-empty">Reading metadata…</p>
              <p v-else-if="attachmentError || documentInfo?.metadataError" class="metadata-empty error" role="alert">
                {{ attachmentError || documentInfo.metadataError }}
              </p>
              <dl v-if="metadataFields.length" class="metadata-grid">
                <template v-for="field in metadataFields" :key="field.key">
                  <dt :title="'/' + field.key">{{ field.label }}</dt>
                  <dd>{{ field.value || '—' }}</dd>
                </template>
              </dl>
              <p v-else-if="!busy && !attachmentError && !documentInfo?.metadataError" class="metadata-empty">
                No information dictionary fields found.
              </p>
            </div>
          </template>
        </section>
      </aside>
    </div>

    <XmpInspector v-if="xmpOpen" @close="xmpOpen = false" />

    <div v-if="pendingPasswordFile" class="modal-backdrop">
      <form class="password-dialog" @submit.prevent="submitPassword">
        <h2>Password required</h2>
        <p>{{ pendingPasswordFile.name }}</p>
        <label for="password">PDF password</label>
        <input id="password" v-model="password" type="password" autofocus required>
        <p v-if="openError" class="error" role="alert">{{ openError }}</p>
        <div class="detail-actions">
          <button type="button" class="button secondary" @click="cancelPassword">Cancel</button>
          <button type="submit" class="button primary">Unlock</button>
        </div>
      </form>
    </div>

    <div v-if="dragDepth > 0 && !locked && !pendingPasswordFile && !xmpOpen" class="drop-overlay">
      <strong>Drop PDF to open</strong>
    </div>
  </div>
</template>

<style>
:root {
  font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", system-ui, sans-serif;
  color: #18181b;
  background: #fafafa;
  font-size: 13px;
  --surface: #fff;
  --surface-alt: #f4f4f5;
  --canvas: #ededf0;
  --border: #e4e4e7;
  --text: #18181b;
  --muted: #71717a;
  --accent: #18181b;
  --accent-foreground: #fafafa;
  --accent-hover: #3f3f46;
  --selected: #e9e9eb;
  --ring: #a1a1aa;
  --error: #b91c1c;
  color-scheme: light;
}
* { box-sizing: border-box; }
body { margin: 0; overflow: hidden; }
button, input { font: inherit; }
button { cursor: pointer; color: inherit; }
button:disabled { cursor: default; opacity: .46; }
button:focus-visible, input:focus-visible, [tabindex]:focus-visible { outline: 2px solid var(--ring); outline-offset: -2px; }
.app { display: grid; grid-template-rows: 54px minmax(0, 1fr); height: 100vh; width: 100%; min-height: 0; overflow: hidden; }
.topbar { display: flex; align-items: center; gap: 18px; padding: 0 14px; background: var(--surface); border-bottom: 1px solid var(--border); min-width: 0; }
.document-title { display: flex; flex-direction: column; min-width: 0; flex: 1; gap: 1px; }
.document-title > span { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; font-weight: 600; }
.document-title > small { color: var(--muted); font-size: 11px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.top-actions { display: flex; align-items: center; gap: 8px; flex-shrink: 0; margin-left: auto; }
.layout-controls { display: flex; align-items: center; gap: 3px; border: 1px solid var(--border); border-radius: 7px; padding: 2px; background: var(--surface); }
.sidebar-toggle { height: 28px; width: 31px; border: 0; border-radius: 4px; background: transparent; display: grid; place-items: center; color: var(--muted); }
.sidebar-toggle:hover { background: var(--surface-alt); color: var(--text); }
.sidebar-toggle.active { background: var(--selected); color: var(--text); }
.sidebar-icon { position: relative; display: block; width: 17px; height: 14px; border: 1.5px solid currentColor; border-radius: 3px; overflow: hidden; }
.sidebar-icon::before { content: ''; position: absolute; top: 0; bottom: 0; width: 5px; background: transparent; }
.sidebar-icon.left::before { left: 0; border-right: 1.5px solid currentColor; }
.sidebar-icon.right::before { right: 0; border-left: 1.5px solid currentColor; }
.sidebar-toggle.active .sidebar-icon::before { background: currentColor; opacity: .8; }
.top-divider { height: 22px; width: 1px; background: var(--border); }

.button { display: inline-flex; align-items: center; justify-content: center; gap: 6px; padding: 7px 12px; min-height: 32px; border: 1px solid transparent; border-radius: 6px; font-weight: 550; white-space: nowrap; }
.primary { background: var(--accent); color: var(--accent-foreground); }
.primary:not(:disabled):hover { background: var(--accent-hover); }
.secondary { background: var(--surface); border-color: var(--border); }
.secondary:not(:disabled):hover, .subtle:not(:disabled):hover { background: var(--surface-alt); }
.subtle { background: transparent; }
.workspace { display: grid; grid-template-rows: minmax(0, 1fr); min-height: 0; min-width: 0; overflow: hidden; }
.splitter { cursor: col-resize; touch-action: none; user-select: none; background: var(--surface-alt); position: relative; z-index: 1; border-inline: 1px solid var(--border); }
.splitter::after { content: ''; position: absolute; width: 2px; height: 30px; border-radius: 2px; left: 50%; top: 50%; transform: translate(-50%, -50%); background: var(--ring); }
.splitter:hover, .splitter.dragging, .splitter:focus-visible { background: var(--selected); }
.splitter:hover::after, .splitter.dragging::after, .splitter:focus-visible::after { background: var(--accent); }
.workspace.resizing, .workspace.resizing * { cursor: col-resize !important; user-select: none !important; }
.pages-panel, .attachments-panel { display: flex; flex-direction: column; min-height: 0; min-width: 0; overflow: hidden; background: var(--surface); }
.pages-panel, .attachments-panel { background: var(--surface-alt); }

.panel-heading { flex-shrink: 0; display: flex; justify-content: space-between; align-items: center; min-height: 43px; padding: 0 14px; border-bottom: 1px solid var(--border); background: var(--surface); }
.panel-heading h2 { font-size: 13px; font-weight: 600; margin: 0; }
.panel-heading > span { color: var(--muted); font-size: 11px; font-variant-numeric: tabular-nums; }
.details-tabs { display: flex; flex-shrink: 0; gap: 3px; margin: 10px 12px; padding: 3px; border-radius: 7px; background: var(--selected); }
.details-tab { display: flex; justify-content: center; align-items: center; gap: 5px; flex: 1; min-width: 0; border: 0; border-radius: 5px; background: transparent; color: var(--muted); font-size: 12px; font-weight: 550; padding: 7px 3px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.details-tab:hover { color: var(--text); }
.details-tab[aria-selected="true"] { color: var(--text); background: var(--surface); box-shadow: 0 1px 3px #00000014; }
.tab-count { font-size: 10px; font-variant-numeric: tabular-nums; color: var(--muted); }
.details-body { display: flex; flex: 1; flex-direction: column; min-height: 0; min-width: 0; overflow: hidden; }
.metadata-body { display: flex; flex: 1; flex-direction: column; min-width: 0; min-height: 0; gap: 10px; overflow: auto; padding: 0 12px 12px; }
.metadata-card { flex-shrink: 0; border: 1px solid var(--border); border-radius: 8px; background: var(--surface); overflow: hidden; }
.metadata-card h3 { margin: 0; padding: 11px 12px; border-bottom: 1px solid var(--border); font-size: 12px; font-weight: 600; }
.metadata-grid { display: grid; grid-template-columns: minmax(0, 36%) minmax(0, 1fr); margin: 0; font-size: 12px; line-height: 1.55; }
.metadata-grid dt, .metadata-grid dd { padding: 9px 10px; margin: 0; border-bottom: 1px solid var(--border); overflow-wrap: anywhere; min-width: 0; }
.metadata-grid dt { color: var(--muted); font-size: 11px; }
.metadata-grid dd { white-space: pre-wrap; user-select: text; }
.metadata-grid > :nth-last-child(-n+2) { border-bottom: 0; }
.metadata-card-action { display: flex; padding: 10px; border-top: 1px solid var(--border); }
.metadata-card-action .button { width: 100%; }
.metadata-empty { color: var(--muted); padding: 10px 12px; margin: 0; line-height: 1.5; font-size: 12px; overflow-wrap: anywhere; }

.page-list { display: flex; flex-direction: column; align-items: center; flex: 1; min-height: 0; gap: 8px; overflow: auto; padding: 10px 8px; }
.thumb-button { flex-shrink: 0; display: flex; flex-direction: column; align-items: center; gap: 5px; width: 100%; padding: 8px 3px 6px; background: transparent; border: 1px solid transparent; border-radius: 5px; color: var(--muted); font-size: 11px; }
.thumb-button:hover { background: var(--surface-alt); }
.thumb-button.active { background: var(--selected); border-color: var(--ring); color: var(--text); font-weight: 650; }
.thumb-button > .page-wrapper { width: 100%; min-height: 60px; display: flex; justify-content: center; }
.thumbnail .page-raster:empty { width: 98px; height: 126px; background: var(--selected); }
.viewer-panel { display: grid; grid-template-rows: 43px minmax(0, 1fr); min-width: 0; min-height: 0; overflow: hidden; }
.toolbar { display: flex; align-items: center; justify-content: safe center; gap: 5px; background: var(--surface); border-bottom: 1px solid var(--border); padding: 0 8px; overflow-x: auto; }
.toolbar-group { display: flex; align-items: center; gap: 4px; flex-shrink: 0; }
.tool { border: 1px solid transparent; background: transparent; padding: 4px 7px; height: 29px; white-space: nowrap; border-radius: 4px; }
.toolbar-group .tool { min-width: 27px; padding: 3px 5px; font-size: 17px; }
.tool:not(:disabled):hover, .tool.pressed { border-color: var(--border); background: var(--selected); }
.page-number { border: 1px solid var(--border); border-radius: 4px; color: var(--text); background: var(--surface); width: 38px; height: 26px; text-align: center; }
.page-total { padding: 0 3px; white-space: nowrap; }
.toolbar-divider { width: 1px; height: 19px; background: var(--border); flex-shrink: 0; margin: 0 4px; }
.zoom-value { min-width: 40px; text-align: center; font-variant-numeric: tabular-nums; }
.viewer { position: relative; overflow: auto; min-height: 0; min-width: 0; background: var(--canvas); overscroll-behavior: contain; overflow-anchor: none; }
.empty-view { min-height: 100%; display: flex; flex-direction: column; align-items: center; justify-content: center; text-align: center; padding: 24px; gap: 13px; }
.empty-document-icon { width: 64px; height: 80px; position: relative; border: 1.5px solid var(--ring); border-radius: 8px; background: var(--surface); display: flex; align-items: flex-end; justify-content: center; padding-bottom: 12px; color: var(--muted); font-weight: 700; font-size: 14px; letter-spacing: .5px; }
.empty-document-icon::after { content: ''; position: absolute; top: 12px; left: 13px; width: 36px; height: 2px; background: var(--ring); box-shadow: 0 9px 0 var(--ring), 0 18px 0 var(--ring); }
.empty-view h1 { margin: 0; font-size: 23px; letter-spacing: -.7px; }
.empty-view p { max-width: 345px; color: var(--muted); margin: 0; line-height: 1.65; }
.empty-view .button { margin-top: 6px; }
.page-stage { display: flex; flex-direction: column; align-items: center; gap: 20px; width: max-content; min-width: 100%; padding: 16px 16px 24px; }
.document-page { flex-shrink: 0; position: relative; background: #fff; box-shadow: 0 1px 5px #1c2a4428; }
.document-page > .page-wrapper { width: 100%; height: 100%; overflow: hidden; }
.document-page .page-raster { min-height: 100%; }
.document-page .page-raster canvas { box-shadow: none; }
.document-page .page-error { position: absolute; inset: 0 auto auto 0; }
.page-wrapper { min-width: 0; }
.page-raster { display: flex; justify-content: center; }
.page-raster canvas { display: block; flex-shrink: 0; background: #fff; box-shadow: 0 1px 5px #1c2a4428; }
.thumbnail .page-raster canvas { box-shadow: 0 1px 3px #1c2a4430; }
.page-error { display: block; max-width: 420px; padding: 12px; color: var(--error); }
.empty-sidebar, .selection-hint { padding: 16px 13px; color: var(--muted); line-height: 1.5; font-size: 12px; }
.panel-message { padding: 18px 14px; font-size: 12px; }
.panel-message p { color: var(--muted); line-height: 1.5; }
.filter-wrap { padding: 0 12px 10px; }
.filter-input { width: 100%; padding: 7px 9px; border: 1px solid var(--border); border-radius: 6px; color: var(--text); background: var(--surface); }
.attachment-list:has(+ .attachment-details) { max-height: 42%; }
.attachment-list { display: flex; flex-direction: column; gap: 6px; overflow-y: auto; flex: 0 1 auto; min-height: 0; padding: 0 12px 12px; }
.attachment-row { display: flex; align-items: center; flex-shrink: 0; width: 100%; text-align: left; gap: 9px; padding: 9px 10px; background: var(--surface); border: 1px solid var(--border); border-radius: 7px; }
.attachment-row:hover { border-color: var(--ring); }
.attachment-row.active { background: var(--selected); border-color: var(--ring); }
.file-icon { display: grid; place-items: center; flex-shrink: 0; width: 35px; height: 37px; border: 1px solid var(--border); background: var(--surface-alt); border-radius: 5px; color: var(--muted); font-size: 9px; font-weight: 700; }

.attachment-name { display: flex; flex-direction: column; min-width: 0; flex: 1; gap: 4px; }
.attachment-name > strong { font-size: 12px; font-weight: 580; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.attachment-name > small, .file-size { color: var(--muted); font-size: 10px; white-space: nowrap; }

.attachment-details { border-top: 1px solid var(--border); background: var(--surface); padding: 14px; overflow-y: auto; min-height: 0; flex: 1 1 auto; }
.detail-title { display: flex; flex-direction: column; gap: 5px; overflow-wrap: anywhere; }
.detail-title strong { font-size: 12px; }
.detail-title small { color: var(--muted); }
.detail-grid { display: grid; grid-template-columns: 91px minmax(0, 1fr); gap: 8px 6px; font-size: 11px; margin: 15px 0; }
.detail-grid dt { color: var(--muted); }
.detail-grid dd { margin: 0; overflow-wrap: anywhere; }
.detail-actions { display: flex; flex-wrap: wrap; justify-content: flex-end; gap: 6px; }
.save-field { display: flex; flex-direction: column; gap: 5px; margin: 12px 0; color: var(--muted); font-size: 11px; }
.export-notice { margin: 10px 0 0; color: var(--muted); font-size: 11px; line-height: 1.5; overflow-wrap: anywhere; }
.attachment-preview { padding-top: 12px; }
.preview-heading { display: flex; align-items: center; gap: 5px; justify-content: space-between; font-size: 11px; font-weight: 600; }
.preview-heading small { font-weight: 400; color: var(--muted); }
.attachment-preview pre { white-space: pre-wrap; overflow-wrap: anywhere; font: 10px/1.6 ui-monospace, SFMono-Regular, Menlo, monospace; background: var(--surface-alt); padding: 9px; border: 1px solid var(--border); border-radius: 4px; max-height: 240px; overflow-y: auto; user-select: text; }
.error { color: var(--error) !important; }
.muted { color: var(--muted); }
.modal-backdrop, .drop-overlay { position: fixed; inset: 0; z-index: 20; display: grid; place-items: center; background: #192b4870; }
.password-dialog { min-width: 310px; max-width: 90%; padding: 22px; background: var(--surface); border-radius: 8px; box-shadow: 0 10px 30px #15243b40; }
.password-dialog h2 { font-size: 18px; margin: 0 0 9px; }
.password-dialog p { color: var(--muted); overflow-wrap: anywhere; }
.password-dialog label { display: block; margin: 13px 0 5px; }
.password-dialog input { display: block; width: 100%; padding: 8px; border: 1px solid var(--border); border-radius: 4px; margin-bottom: 17px; }
.drop-overlay { pointer-events: none; background: #71717a22; border: 3px dashed var(--accent); font-size: 22px; color: var(--accent); }
.drop-overlay strong { padding: 16px 24px; background: var(--surface); border-radius: 8px; }
@media (max-width: 950px) {
  .toolbar { justify-content: flex-start; }
  .rotate-button span { display: none; }
}
@media (max-width: 699px) {
  .topbar { gap: 10px; padding: 0 9px; }
  .top-actions { gap: 5px; }
  .details-tabs { margin: 8px 6px; }
  .details-tab { font-size: 11px; }
  .tab-count { display: none; }
  .metadata-body { padding-inline: 6px; }
}
@media (prefers-color-scheme: dark) {
  :root { color-scheme: dark; --surface: #18181b; --surface-alt: #202023; --canvas: #101012; --border: #35353a; --text: #fafafa; --muted: #a1a1aa; --accent: #fafafa; --accent-foreground: #18181b; --accent-hover: #d4d4d8; --selected: #303035; --ring: #71717a; --error: #fca5a5; color: var(--text); background: #18181b; }
  .details-tab[aria-selected="true"] { box-shadow: 0 1px 3px #00000040; }
}
</style>
