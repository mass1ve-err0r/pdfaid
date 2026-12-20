<script setup>
import { onBeforeUnmount, onMounted, ref, watch } from 'vue'

const props = defineProps({
  pdf: { type: Object, required: true },
  number: { type: Number, required: true },
  zoom: { type: Number, default: 1 },
  rotation: { type: Number, default: 0 },
  fit: { type: Boolean, default: false },
  availableWidth: { type: Number, default: 600 },
  thumbnail: { type: Boolean, default: false },
  lazy: { type: Boolean, default: false },
  observerRoot: { type: Object, default: null },
})

const emit = defineEmits(['scale'])
const host = ref(null)
const error = ref('')
const visible = ref(!props.thumbnail && !props.lazy)
let observer
let task
let generation = 0

async function render() {
  if (!visible.value || !host.value) return
  const token = ++generation
  task?.cancel()
  task = null
  error.value = ''
  try {
    const page = await props.pdf.getPage(props.number)
    if (token !== generation || !host.value) return
    const rotation = (page.rotate + props.rotation) % 360
    const base = page.getViewport({ scale: 1, rotation })
    const fitScale = Math.max(0.05, props.availableWidth / base.width)
    const scale = props.thumbnail ? fitScale : props.fit ? Math.min(fitScale, 4) : props.zoom
    const viewport = page.getViewport({ scale, rotation })
    // Bound the backing raster to keep very large pages and zoom levels usable.
    const pixelRatio = Math.min(window.devicePixelRatio || 1, 2,
      Math.sqrt(16_000_000 / (viewport.width * viewport.height)),
      8192 / Math.max(viewport.width, viewport.height))
    const canvas = document.createElement('canvas')
    canvas.width = Math.max(1, Math.floor(viewport.width * pixelRatio))
    canvas.height = Math.max(1, Math.floor(viewport.height * pixelRatio))
    canvas.style.width = `${viewport.width}px`
    canvas.style.height = `${viewport.height}px`
    canvas.setAttribute('aria-label', `PDF page ${props.number}`)
    canvas.setAttribute('role', 'img')

    task = page.render({
      canvasContext: canvas.getContext('2d', { alpha: false }),
      viewport,
      transform: [pixelRatio, 0, 0, pixelRatio, 0, 0],
      background: '#ffffff'
    })
    await task.promise
    if (token !== generation || !host.value) return
    host.value.replaceChildren(canvas)
    if (!props.thumbnail) emit('scale', scale)
  } catch (e) {
    if (token === generation && e?.name !== 'RenderingCancelledException') {
      host.value?.replaceChildren()
      error.value = e?.message || String(e)
    }
  } finally {
    if (token === generation) task = null
  }
}

onMounted(() => {
  if ((props.thumbnail || props.lazy) && 'IntersectionObserver' in window) {
    observer = new IntersectionObserver(entries => {
      const intersects = entries.some(entry => entry.isIntersecting)
      if (intersects && !visible.value) {
        visible.value = true
        render()
      } else if (!intersects && visible.value && props.lazy) {
        visible.value = false
        generation++
        task?.cancel()
        task = null
        host.value?.replaceChildren()
      }
      // Thumbnails retain small rasters once seen; main pages release them.
    }, { root: props.observerRoot, rootMargin: '240px' })
    observer.observe(host.value)
  } else {
    visible.value = true
    render()
  }
})

watch(() => [
  props.pdf, props.number, props.zoom, props.rotation, props.fit, props.availableWidth
], render)

onBeforeUnmount(() => {
  generation++
  task?.cancel()
  observer?.disconnect()
})
</script>

<template>
  <div class="page-wrapper" :class="{ thumbnail }">
    <div ref="host" class="page-raster" />
    <small v-if="error" class="page-error">{{ thumbnail ? 'Unavailable' : error }}</small>
  </div>
</template>
