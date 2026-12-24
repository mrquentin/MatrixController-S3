// Saves pictures of the simulated panel as PNG files, without a browser. Time is simulated, so the same
// command gives the same files every time, and a long wait takes a moment. See "Pictures from the command
// line" in README.md, or run it with --help. Build first: python simulator/build.py
import {mkdirSync, writeFileSync} from 'node:fs'
import path from 'node:path'
import {parseArgs} from 'node:util'
import {crc32, deflateSync} from 'node:zlib'

// The clock shows local time
process.env.TZ ??= 'America/Toronto'

const WIDTH = 128, HEIGHT = 64
const FRAME_MS = 16 // like FrameIntervalMs in src/main.cpp
const LED = 8 // pixels in the PNG per LED, one of them the gap to the next
const GAP = [8, 9, 11], UNLIT = [25, 27, 32]

// In the order of the firmware's or the simulator's own numbers (simulator/F1Sessions.cpp, faults.cpp, boot.cpp)
const WEATHER = {clear: 0, cloudy: 3, rain: 61, snow: 71, storm: 95}
const FLAGS = {green: 1, yellow: 2, 'safety-car': 4, red: 5, vsc: 6, 'vsc-ending': 7}
const SESSIONS = ['race', 'sprint', 'practice', 'q1', 'q2', 'q3', 'sq1', 'sq2', 'sq3', 'testing']
const STATES = ['before-start', 'running', 'suspended', 'player-paused', 'finished', 'closed', 'none']
const REPLIES = ['ok', 'http-error', 'timeout', 'unreachable', 'city-not-found', 'forecast-unavailable', 'no-session']
const NETWORKS = ['joins', 'wrong-password', 'not-found']
const numbered = names => Object.fromEntries(names.map((name, i) => [name, i]))
const names = choices => Object.keys(choices).join(', ')

const HELP = `Usage: node simulator/shot.mjs [options]

  --app NAME          clock (default), weather, f1 or text
  --config JSON       settings of that app, e.g. '{"message":"Hi"}'. --describe lists them
  --at MS[,MS...]     when to take pictures, in simulated ms after the start (default 1000)
  --time ISO          what time it is at 0 ms (default 2026-06-01T14:42:00Z), shown in TZ (default America/Toronto)
  --weather NAME      ${names(WEATHER)}
  --session NAME      F1: ${SESSIONS.join(', ')}
  --state NAME        F1: ${STATES.join(', ')} (default running)
  --flag NAME         F1: ${names(FLAGS)}
  --pit-closed        F1: the pit lane is closed
  --reply NAME        what the app's server answers: ${REPLIES.join(', ')}
  --latency MS        how long each answer takes
  --boot              the startup screens instead of an app
  --network NAME      --boot: what the WiFi network does: ${NETWORKS.join(', ')}
  --phone             --boot: a phone has joined the setup network
  --change MS:NAME=VALUE
                      changes one of the options from --weather to --phone at that time; may be repeated,
                      e.g. --change 5000:flag=red --change 9000:reply=timeout --change 12000:pit-closed=true
  --describe          print every app's settings and exit
  --out DIR           where to put the pictures (default simulator/shots)
  --name NAME         start of the file names (default: the app, or boot)`

function fail(message) {
    console.error(message)
    process.exit(1)
}

/** The number for a name given on the command line. */
function choose(option, choices, name) {
    if (!Object.hasOwn(choices, name)) fail(`--${option} ${name}: choose one of ${names(choices)}`)
    return choices[name]
}

function milliseconds(option, text) {
    if (!/^\d{1,9}$/.test(text)) fail(`--${option} takes whole milliseconds, not "${text}"`)
    return Number(text)
}

const yesOrNo = (option, text) => choose(option, {true: true, false: false}, text)

// What --change can change: how to read each value, and what it is unless given
const CONDITIONS = {
    weather: [(option, name) => choose(option, WEATHER, name), 'clear'],
    session: [(option, name) => choose(option, numbered(SESSIONS), name), 'race'],
    state: [(option, name) => choose(option, numbered(STATES), name), 'running'],
    flag: [(option, name) => choose(option, FLAGS, name), 'green'],
    'pit-closed': [yesOrNo, 'false'],
    reply: [(option, name) => choose(option, numbered(REPLIES), name), 'ok'],
    latency: [milliseconds, '0'],
    network: [(option, name) => choose(option, numbered(NETWORKS), name), 'joins'],
    phone: [yesOrNo, 'false'],
}

let options
try {
    const text = {type: 'string'}, yes = {type: 'boolean'}
    options = parseArgs({options: {
        app: {...text, default: 'clock'}, config: {...text, default: '{}'}, at: {...text, default: '1000'},
        time: {...text, default: '2026-06-01T14:42:00Z'}, weather: text, session: text, state: text, flag: text,
        'pit-closed': yes, reply: text, latency: text, boot: yes, network: text, phone: yes,
        change: {...text, multiple: true, default: []}, describe: yes, out: text, name: text, help: yes,
    }}).values
} catch (error) {
    fail(`${error.message}\n\n${HELP}`)
}
if (options.help) {
    console.log(HELP)
    process.exit()
}

function png(leds) {
    const width = WIDTH * LED
    const rows = Buffer.alloc((width * 3 + 1) * HEIGHT * LED) // each row starts with its filter, 0
    for (let y = 0; y < HEIGHT * LED; y++) {
        for (let x = 0; x < width; x++) {
            const i = (Math.floor(y / LED) * WIDTH + Math.floor(x / LED)) * 3
            const led = leds.subarray(i, i + 3)
            const gap = x % LED === LED - 1 || y % LED === LED - 1
            rows.set(gap ? GAP : led.some(value => value) ? led : UNLIT, y * (width * 3 + 1) + 1 + x * 3)
        }
    }
    const chunk = (type, data) => {
        const body = Buffer.concat([Buffer.from(type), data])
        const length = Buffer.alloc(4), checksum = Buffer.alloc(4)
        length.writeUInt32BE(data.length)
        checksum.writeUInt32BE(crc32(body))
        return Buffer.concat([length, body, checksum])
    }
    const header = Buffer.alloc(13)
    header.writeUInt32BE(width, 0)
    header.writeUInt32BE(HEIGHT * LED, 4)
    header.set([8, 2], 8) // 8 bits per channel, RGB
    return Buffer.concat([Buffer.from('\x89PNG\r\n\x1a\n', 'latin1'), chunk('IHDR', header),
        chunk('IDAT', deflateSync(rows)), chunk('IEND', Buffer.alloc(0))])
}

const times = options.at.split(',').map(text => milliseconds('at', text)).sort((a, b) => a - b)
const start = Date.parse(options.time)
if (Number.isNaN(start)) fail(`--time ${options.time} isn't a date and time`)
const conditions = {}
for (const [name, [read, fallback]] of Object.entries(CONDITIONS)) conditions[name] = read(name, String(options[name] ?? fallback))
const changes = options.change.map(text => {
    const [, ms, name, value] = /^(\d+):([a-z-]+)=(.+)$/.exec(text) ?? fail(`--change takes MS:NAME=VALUE, not "${text}"`)
    if (!Object.hasOwn(CONDITIONS, name)) fail(`--change ${text}: choose one of ${names(CONDITIONS)}`)
    return {ms: milliseconds('change', ms), name, value: CONDITIONS[name][0](name, value)}
}).sort((a, b) => a.ms - b.ms)
let config
try {
    config = JSON.parse(options.config)
} catch (error) {
    fail(`--config isn't JSON: ${error.message}`)
}

const {default: createMatrix} = await import('../ui/simulator/generated/matrix.mjs')
    .catch(error => fail(`Build the simulator first: python simulator/build.py\n${error.message}`))
let matrix = await createMatrix()

function request(action, body = {}) {
    const answer = matrix.ccall('requestApps', 'string', ['string', 'string'], [action, JSON.stringify(body)])
    return answer ? JSON.parse(answer) : fail(`${action} ${JSON.stringify(body)}: ${matrix.ccall('requestError', 'string', [], [])}`)
}

function applyFaults() {
    matrix._setFaults(conditions.latency, conditions.reply, conditions.reply, 0)
}

applyFaults()
matrix.ccall('initPanel', null, ['string'],
    [JSON.stringify({active: 'clock', apps: {weather: {city: 'Montreal'}, f1: {host: 'simulator'}}})])
const {apps} = request('describe')
if (options.describe) {
    console.log(JSON.stringify(apps, null, 2))
    process.exit()
}

const drawApp = ms => matrix._frame(ms, start + ms, conditions.weather, conditions.flag, conditions['pit-closed'])

let bootedMs = 0
/** Like ui/simulator/board.svelte.ts: a board that restarts carries on in a new instance, as its memory is empty. */
async function drawBoot(ms) {
    for (;;) {
        matrix._setAccelerometer(true, 0, -1, 0) // hanging upright
        matrix._setWifi(conditions.network, conditions.phone)
        matrix._runBoard(ms - bootedMs)
        if (matrix._boardState() !== 3) return matrix._boardPixels()
        const kept = matrix.HEAPU8.slice(matrix._rtcMemory(), matrix._rtcMemory() + matrix._rtcMemorySize())
        bootedMs += matrix._boardMillis()
        matrix = await createMatrix()
        matrix.HEAPU8.set(kept, matrix._rtcMemory())
        console.log(`(the board restarted at ${bootedMs} ms)`)
    }
}

/** Runs the firmware up to ms and returns where its picture is in memory. */
async function frameAt(ms) {
    while (changes.length && changes[0].ms <= ms) {
        const {name, value} = changes.shift()
        conditions[name] = value
        applyFaults()
        if (name === 'session' || name === 'state') matrix._selectF1Session(conditions.session, conditions.state)
    }
    return options.boot ? drawBoot(ms) : drawApp(ms)
}

if (!options.boot) {
    const app = apps.find(({id}) => id === options.app)
    if (!app) fail(`--app ${options.app}: choose one of ${apps.map(({id}) => id).join(', ')}`)
    const unknown = Object.keys(config).filter(key => !app.schema.some(setting => setting.key === key))
    if (unknown.length) fail(`${options.app} has no setting ${unknown.join(', ')}, only ${app.schema.map(({key}) => key).join(', ')}`)
    drawApp(0) // sets the simulated clock, which a session starts at
    matrix._selectF1Session(conditions.session, conditions.state)
    request('configure', {id: options.app, config})
    request('activate', {id: options.app})
}

const out = options.out ?? path.join(import.meta.dirname, 'shots')
mkdirSync(out, {recursive: true})
let now = 0
for (const time of times) {
    for (; now < time; now += FRAME_MS) await frameAt(now)
    const pixels = await frameAt(time)
    now = time + FRAME_MS
    const leds = matrix.HEAPU8.slice(pixels, pixels + WIDTH * HEIGHT * 3)
    const file = path.join(out, `${options.name ?? (options.boot ? 'boot' : options.app)}-${time}.png`)
    writeFileSync(file, png(leds))
    let lit = 0
    for (let i = 0; i < leds.length; i += 3) if (leds[i] || leds[i + 1] || leds[i + 2]) lit++
    const stage = options.boot ? `, ${['starting', 'WiFi setup', 'the apps start here'][matrix._boardState()]}` : ''
    console.log(`${file}: ${lit} LEDs lit${stage}`)
}
