<script setup>
import { computed, onBeforeUnmount, onMounted, ref, shallowRef } from 'vue'
import { readXmpMetadata } from '../pdf.js'
import { decodeXmp, parseXmp } from '../xmp.js'

const emit = defineEmits(['close'])
const dialog = ref(null)
const mode = ref('tree')
const loading = ref(true)
const error = ref('')
const parseError = ref('')
const source = ref('')
const byteCount = ref(0)
const rows = shallowRef([])
const collapsed = shallowRef(new Set())
const search = ref('')
let alive = true

const keyword = computed(() => search.value.trim().toLowerCase())
const visibleRows = computed(() => {
  if (keyword.value) {
    const matching = new Set()
    for (const row of rows.value) {
      if (!row.name.toLowerCase().includes(keyword.value) &&
          !row.value.toLowerCase().includes(keyword.value)) continue
      // Retain every ancestor so results do not lose their RDF context.
      let cursor = row
      while (cursor && !matching.has(cursor.id)) {
        matching.add(cursor.id)
        cursor = rows.value[cursor.parent]
      }
    }
    return rows.value.filter(row => matching.has(row.id))
  }
  const hidden = new Set()
  return rows.value.filter(row => {
    if (hidden.has(row.parent) || collapsed.value.has(row.parent)) {
      hidden.add(row.id)
      return false
    }
    return true
  })
})

function toggle(id) {
  const next = new Set(collapsed.value)
  if (next.has(id)) next.delete(id)
  else next.add(id)
  collapsed.value = next
}

onMounted(async () => {
  dialog.value.showModal()
  try {
    const bytes = await readXmpMetadata()
    if (!alive) return
    byteCount.value = bytes.length
    source.value = decodeXmp(bytes)
    try {
      rows.value = parseXmp(source.value)
      collapsed.value = new Set(rows.value.filter(row => row.depth >= 3 && row.hasChildren).map(row => row.id))
    } catch (e) {
      parseError.value = e?.message || String(e)
      mode.value = 'source'
    }
  } catch (e) {
    if (alive) error.value = e?.message || String(e)
  } finally {
    if (alive) loading.value = false
  }
})

onBeforeUnmount(() => { alive = false })
</script>

<template>
  <dialog ref="dialog" class="xmp-dialog" aria-labelledby="xmp-heading" @close="emit('close')">
    <div class="xmp-window">
      <header class="xmp-header">
        <div>
          <h2 id="xmp-heading">XMP metadata</h2>
          <small v-if="!loading && !error">{{ byteCount.toLocaleString() }} decoded bytes</small>
        </div>
        <button class="button secondary" type="button" @click="dialog.close()">Close</button>
      </header>

      <p v-if="loading" class="xmp-message" role="status">Reading XMP metadata…</p>
      <p v-else-if="error" class="xmp-message error" role="alert">{{ error }}</p>
      <template v-else>
        <div class="xmp-toolbar">
          <div class="xmp-tabs" role="group" aria-label="XMP display">
            <button type="button" class="xmp-tab" :aria-pressed="mode === 'tree'"
                    :disabled="!!parseError" @click="mode = 'tree'">Properties</button>
            <button type="button" class="xmp-tab" :aria-pressed="mode === 'source'"
                    @click="mode = 'source'">XML source</button>
          </div>
          <template v-if="mode === 'tree'">
            <input v-model="search" class="filter-input xmp-search" type="search"
                   placeholder="Search properties…" aria-label="Search XMP properties">
            <button class="button subtle" :disabled="!!keyword" type="button"
                    @click="collapsed = new Set()">Expand all</button>
            <button class="button subtle" :disabled="!!keyword" type="button"
                    @click="collapsed = new Set(rows.filter(row => row.hasChildren).map(row => row.id))">Collapse all</button>
          </template>
        </div>
        <p v-if="parseError" class="xmp-message error" role="alert">{{ parseError }}</p>
        <div v-if="mode === 'tree'" class="xmp-content">
          <table class="xmp-table">
            <colgroup><col style="width: 46%"><col></colgroup>
            <thead><tr><th>Property</th><th>Value</th></tr></thead>
            <tbody>
              <tr v-for="row in visibleRows" :key="row.id">
                <td>
                  <div class="xmp-property" :style="{ paddingLeft: Math.min(row.depth, 12) * 12 + 'px' }">
                    <button v-if="row.hasChildren && !keyword" type="button" class="xmp-disclosure"
                            :aria-expanded="!collapsed.has(row.id)" :aria-label="(collapsed.has(row.id) ? 'Expand ' : 'Collapse ') + row.name"
                            @click="toggle(row.id)">{{ collapsed.has(row.id) ? '▸' : '▾' }}</button>
                    <span v-else class="xmp-spacer" aria-hidden="true" />
                    <span :title="row.name">{{ row.name }}</span>
                  </div>
                </td>
                <td class="xmp-value">{{ row.value }}</td>
              </tr>
            </tbody>
          </table>
          <p v-if="!visibleRows.length" class="xmp-message">No matching properties.</p>
        </div>
        <div v-else class="xmp-content xmp-source"><pre>{{ source }}</pre></div>
      </template>
    </div>
  </dialog>
</template>

<style scoped>
.xmp-dialog { width: min(800px, calc(100vw - 32px)); height: min(580px, calc(100vh - 40px)); max-width: none; max-height: none; padding: 0; overflow: hidden; border: 1px solid var(--border); border-radius: 10px; background: var(--surface); color: var(--text); box-shadow: 0 16px 70px #00000040; }
.xmp-dialog::backdrop { background: #00000060; }
.xmp-window { display: flex; flex-direction: column; min-width: 0; height: 100%; }
.xmp-header { flex-shrink: 0; display: flex; align-items: center; justify-content: space-between; gap: 12px; padding: 15px 16px; border-bottom: 1px solid var(--border); }
.xmp-header h2 { font-size: 15px; font-weight: 600; margin: 0; }
.xmp-header small { display: block; color: var(--muted); font-size: 11px; margin-top: 3px; }
.xmp-toolbar { flex-shrink: 0; display: flex; align-items: center; flex-wrap: wrap; gap: 6px; padding: 10px 12px; border-bottom: 1px solid var(--border); background: var(--surface-alt); }
.xmp-tabs { display: flex; border-radius: 6px; gap: 3px; padding: 3px; background: var(--selected); }
.xmp-tab { border: 0; border-radius: 4px; background: transparent; padding: 5px 9px; color: var(--muted); font-size: 12px; white-space: nowrap; }
.xmp-tab[aria-pressed="true"] { background: var(--surface); color: var(--text); font-weight: 550; box-shadow: 0 1px 3px #00000014; }
.xmp-search { flex: 1; min-width: 145px; width: auto; }
.xmp-toolbar .button { font-size: 11px; padding-inline: 8px; }
.xmp-content { min-height: 0; min-width: 0; flex: 1; overflow: auto; }
.xmp-table { width: 100%; border-collapse: separate; border-spacing: 0; table-layout: fixed; font-size: 12px; line-height: 1.45; }
.xmp-table th { position: sticky; top: 0; z-index: 1; text-align: left; background: var(--surface-alt); color: var(--muted); font-weight: 550; font-size: 11px; }
.xmp-table td, .xmp-table th { padding: 8px 10px; vertical-align: top; border-bottom: 1px solid var(--border); overflow-wrap: anywhere; min-width: 0; }
.xmp-table td:first-child, .xmp-table th:first-child { border-right: 1px solid var(--border); }
.xmp-property { display: flex; align-items: flex-start; gap: 4px; min-width: 0; font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; }
.xmp-property > span:last-child { min-width: 0; user-select: text; overflow-wrap: anywhere; }
.xmp-disclosure, .xmp-spacer { flex: 0 0 15px; width: 15px; height: 18px; }
.xmp-disclosure { border: 0; background: transparent; padding: 0; border-radius: 3px; color: var(--muted); }
.xmp-disclosure:hover { background: var(--selected); color: var(--text); }
.xmp-value { white-space: pre-wrap; user-select: text; }
.xmp-source { background: var(--surface-alt); }
.xmp-source pre { margin: 0; padding: 16px; white-space: pre; font: 12px/1.6 ui-monospace, SFMono-Regular, Menlo, monospace; user-select: text; }
.xmp-message { flex-shrink: 0; padding: 12px 16px; margin: 0; color: var(--muted); line-height: 1.5; overflow-wrap: anywhere; }
</style>
