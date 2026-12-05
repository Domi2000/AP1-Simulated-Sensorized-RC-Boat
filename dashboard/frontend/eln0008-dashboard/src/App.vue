<script setup>
import { ref, computed, watch, onMounted, onBeforeUnmount } from 'vue'
import L from 'leaflet'
import 'leaflet/dist/leaflet.css'

const sample = ref(null)
const apiError = ref(false)
const mapContainer = ref(null)
const polling = new AbortController()
const receivedTimeFormatter = new Intl.DateTimeFormat('en-CA', {
  timeZone: 'America/Toronto',
  year: 'numeric',
  month: 'short',
  day: 'numeric',
  hour: '2-digit',
  minute: '2-digit',
  second: '2-digit',
  hourCycle: 'h23',
  timeZoneName: 'short',
})

const boat = ref(1)
const follow = ref(true)
const history = ref([])
const clock = ref(Date.now())
const metrics = ['Atrazine','Chlorpyrifos','Imidacloprid']
const current = computed(() => boat.value === 1 ? sample.value : null)
const status = computed(() => apiError.value ? 'API unavailable' : !sample.value ? 'Awaiting sample' : clock.value - Date.parse(sample.value.receivedAt) > 30000 ? 'Stale data' : 'Receiving data')
const dialog = ref(null)
const metric = ref('')
const selected = ref(0)
const format = n => Number(n.toPrecision(6)).toString()
function delta(key) {
  if (!current.value || history.value.length < 2) return '—'
  const change = current.value[key] - history.value.at(-2)[key]
  return (change > 0 ? '+' : '') + format(change)
}
const points = computed(() => {
  if (!metric.value || !history.value.length) return []
  const rows = history.value
  const values = rows.map(r => r[metric.value.toLowerCase()])
  const min = Math.min(...values), max = Math.max(...values)
  const start = Date.parse(rows[0].receivedAt), end = Date.parse(rows.at(-1).receivedAt)
  return rows.map((r,i) => ({
    x: 15 + 470 * (Date.parse(r.receivedAt)-start) / (end-start || 1),
    y: max === min ? 65 : 115 - 100*(values[i]-min)/(max-min)
  }))
})
function openTrend(name) {
  metric.value = name
  selected.value = history.value.length-1
  dialog.value.showModal()
}
function locate() {
  if (current.value) map.panTo([current.value.latitude,current.value.longitude])
}
watch(boat, () => updateMarker(current.value))
let map
let marker
let pollTimer

function updateMarker(reading) {
  if (!reading) {
    marker?.remove()
    marker = undefined
    return
  }

  const location = L.latLng(reading.latitude, reading.longitude)
  if (!marker) {
    marker = L.circleMarker(location, {
      radius: 9,
      color: '#1d4ed8',
      fillColor: '#3b82f6',
      fillOpacity: 0.8,
    })
      .addTo(map)
      .bindPopup('Sample location')
    if (follow.value) map.panTo(location)
  } else if (!marker.getLatLng().equals(location, 0)) {
    marker.setLatLng(location)
    if (follow.value) map.panTo(location)
  }
}

async function refreshSample() {
  try {
    const response = await fetch('/api/samples/latest', { signal: polling.signal })
    if (!response.ok) throw new Error('Sample API request failed')

    const { sample: latest } = await response.json()
    if (polling.signal.aborted) return

    clock.value = Date.now()
    if (latest && (latest.receivedAt !== sample.value?.receivedAt || latest.sampleNumber !== sample.value?.sampleNumber)) history.value.push(latest)
    if (!latest) history.value = []
    if (boat.value === 1) updateMarker(latest)
    sample.value = latest
    apiError.value = false
  } catch {
    if (!polling.signal.aborted) apiError.value = true
  } finally {
    if (!polling.signal.aborted) pollTimer = setTimeout(refreshSample, 2000)
  }
}

onMounted(() => {
  map = L.map(mapContainer.value, {
    scrollWheelZoom: false,
  }).setView([43.6532, -79.3832], 13)

  L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
    maxZoom: 19,
    attribution:
      '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
  }).addTo(map)

  map.on('dragstart', () => { follow.value = false })
  void refreshSample()
})

onBeforeUnmount(() => {
  polling.abort()
  clearTimeout(pollTimer)
  map?.remove()
})
</script>
<template>
<div class="shell">
<aside><header>Fleet Monitor</header><small>VESSELS</small>
<button v-for="id in [1,2,3]" :class="{active:boat===id}" @click="boat=id"><b>Boat {{ id }}</b><span>{{ id===1 ? status : 'Not connected' }}</span></button>
</aside>
<main><small>ELN0008 / FLEET</small><h1>Boat {{ boat }}</h1>
<div class="meta"><div>Sample<b>{{ current?.sampleNumber ?? '—' }}</b></div><div>Device uptime<b>{{ current?.sampleUptime ?? '—' }}</b></div><div>Received by backend (ET)<b>{{ current?.receivedAt ? receivedTimeFormatter.format(new Date(current.receivedAt)) : '—' }}</b></div><div v-if="current?.timestamp">Sample time (UTC)<b>{{ current.timestamp }}</b></div></div>
<h2>Pesticide concentrations</h2><div class="cards"><button v-for="name in metrics" :disabled="!current" @click="openTrend(name)"><b>{{ name }}</b><strong>{{ current ? format(current[name.toLowerCase()]) : '—' }} <small>ppm</small></strong><span>{{ delta(name.toLowerCase()) }} vs previous</span><footer>View trend ↗</footer></button></div>
<h2>Vessel location</h2><section><div class="controls"><span>{{ current ? current.latitude + ', ' + current.longitude : 'No position available' }}</span><button :disabled="!current" @click="locate">Locate boat</button><button :disabled="!current" :aria-pressed="follow" @click="follow=!follow; if(follow) locate()">Follow {{ follow && current ? 'on' : 'off' }}</button></div><div v-show="boat===1" ref="mapContainer" class="map"></div><p v-if="boat!==1" class="empty">Boat {{ boat }} is not connected.</p></section>
</main></div>
<dialog ref="dialog"><button class="close" @click="dialog.close()">Close ×</button><small>BOAT 1 · SESSION HISTORY</small><h2>{{ metric }} concentration</h2><p>ppm · Backend receive time (ET)</p><svg viewBox="0 0 500 130" aria-label="Concentration over time"><polyline :points="points.map(p=>p.x+','+p.y).join(' ')" fill="none" stroke="#14816f" stroke-width="2"/><circle v-for="(p,i) in points" :cx="p.x" :cy="p.y" :r="i===selected?6:4" fill="#117564" @click="selected=i"><title>{{ history[i].receivedAt }}</title></circle></svg><input v-if="history.length>1" aria-label="Select sample" type="range" min="0" :max="history.length-1" v-model.number="selected"><p v-if="metric && history[selected]">Sample {{ history[selected].sampleNumber ?? '—' }} · {{ receivedTimeFormatter.format(new Date(history[selected].receivedAt)) }} · <b>{{ format(history[selected][metric.toLowerCase()]) }} ppm</b></p></dialog>
</template>
