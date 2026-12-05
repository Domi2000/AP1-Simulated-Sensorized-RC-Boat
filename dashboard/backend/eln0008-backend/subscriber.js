const http = require('node:http')
const mqtt = require('mqtt')

let latestSample = null

const useMock = process.env.ELN0008_SOURCE === 'mock'
const topic = useMock
  ? 'eln0008/demo/7b92c4e1/telemetry'
  : 'boat/boat-20261110-k3q7xz/telemetry'
const broker = useMock
  ? 'mqtt://broker.hivemq.com:1883'
  : 'mqtt://test.mosquitto.org:1883'
const client = mqtt.connect(broker)

client.on('connect', () => {
  console.log('Connected to MQTT broker:', broker)

  client.subscribe(topic, (error, granted) => {
    if (error || !granted?.length || granted[0].qos === 128) {
      console.error(
        'Subscription failed:',
        error?.message || 'Subscription rejected by the broker'
      )
      return
    }

    console.log(`Subscribed to: ${topic}. Waiting for messages...`)
  })
})

function parseRemoteSample(text) {
  const match = text.trim().match(
    /^SAMPLE (\d+): TIME: (\d{2,}:[0-5]\d:[0-5]\d), LAT\/LONG\/ALT: ([^,\s]+),([^,\s]+),([^,\s]+) ATRAZINE: (\S+) ppb, CHLORPYRIFOS: (\S+) ppb, IMIDACLOPRID: (\S+) ppb$/
  )
  if (!match) return null

  const [, sampleNumber, sampleUptime, latitude, longitude, altitude,
    atrazine, chlorpyrifos, imidacloprid] = match

  return {
    sampleNumber: Number(sampleNumber),
    sampleUptime,
    latitude: Number(latitude),
    longitude: Number(longitude),
    altitude: Number(altitude),
    atrazine: Number(atrazine) / 1000,
    chlorpyrifos: Number(chlorpyrifos) / 1000,
    imidacloprid: Number(imidacloprid) / 1000,
  }
}

client.on('message', (receivedTopic, message) => {
  if (receivedTopic !== topic) return

  let data
  try {
    data = useMock ? JSON.parse(message.toString()) : parseRemoteSample(message.toString())
  } catch (error) {
    console.error('Message ignored: invalid JSON.', error.message)
    return
  }

  if (data === null || typeof data !== 'object' || Array.isArray(data)) {
    console.error('Message ignored: expected', useMock ? 'a JSON object' : 'a SAMPLE line')
    return
  }

  const { atrazine, chlorpyrifos, imidacloprid, latitude, longitude, timestamp } = data
  const validSourceFields = useMock
    ? typeof timestamp === 'string' && Number.isFinite(Date.parse(timestamp))
    : Number.isSafeInteger(data.sampleNumber) && Number.isFinite(data.altitude)
  const validSample =
    [atrazine, chlorpyrifos, imidacloprid, latitude, longitude].every(Number.isFinite) &&
    Math.abs(latitude) <= 90 &&
    Math.abs(longitude) <= 180 &&
    validSourceFields

  if (!validSample) {
    console.error('Message ignored: invalid sample fields')
    return
  }

  latestSample = {
    ...data,
    receivedAt: new Date().toISOString(),
  }

  console.log('Received sample:', data.sampleNumber ?? 'mock', 'on', receivedTopic)
  console.log('Atrazine:', atrazine, 'ppm')
  console.log('Chlorpyrifos:', chlorpyrifos, 'ppm')
  console.log('Imidacloprid:', imidacloprid, 'ppm')
  console.log('Latitude:', latitude)
  console.log('Longitude:', longitude)
  if (useMock) console.log('Sample Time (UTC):', timestamp)
  else console.log('Sensor uptime:', data.sampleUptime)
  console.log('Received by Backend (local):', new Date(latestSample.receivedAt).toString())
})

client.on('error', (error) => {
  console.error('MQTT error:', error.message)
})

const server = http.createServer((req, res) => {
  if (req.method !== 'GET' || req.url !== '/api/samples/latest') {
    res.writeHead(404)
    res.end('Not found')
    return
  }

  res.writeHead(200, {
    'Content-Type': 'application/json',
    'Cache-Control': 'no-store',
  })
  res.end(JSON.stringify({ sample: latestSample }))
})

server.listen(3000, '127.0.0.1', () => {
  console.log('Sample API: http://127.0.0.1:3000/api/samples/latest')
})
