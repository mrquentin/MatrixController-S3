import type {OrientationMode, OrientationStatus} from '$lib/interfaces'
import createMatrix from './generated/matrix.mjs'

type Matrix = Awaited<ReturnType<typeof createMatrix>>

/** What the accelerometer measures with the panel at rest, in g along its axes; null without a sensor. */
const gravity = {
    upright: [0, -1, 0],
    upsideDown: [0, 1, 0],
    side: [1, 0, 0],
    flat: [0, 0, 1],
    missing: null,
}
const networks = {joins: 0, wrongPassword: 1, notFound: 2}

/** Set by BoardControls.svelte. The mode is the saved setting while Flip is off. */
export const controls = $state({
    hang: 'upright' as keyof typeof gravity,
    mode: 'auto' as Exclude<OrientationMode, 'upsideDown'>,
    network: 'joins' as keyof typeof networks,
    phone: false,
})
export const status = $state({
    stage: 'apps' as 'starting' | 'setup' | 'apps',
    /** What the firmware tells about itself, as on the web UI's status page */
    orientation: {sensor: true, mode: 'auto', upsideDown: false} as OrientationStatus,
})

/** Flip is the firmware's Flipped mode, whatever else is chosen. */
export const chosenMode = (flipped: boolean): OrientationMode => flipped ? 'upsideDown' : controls.mode

// A restarted board runs in a module instance of its own, with its memory as empty as the real one's.
// Until the first restart there is only the page's instance, which starts straight in the apps.
let board: Matrix | null = null
let booting = false
// In the page's simulated time, like now
let poweredAt = 0
let now = 0
let savedMode: OrientationMode | null = null
let described = ''

/** While an instance starts. That takes real time, during which the board's clock stands still. */
export let loading: Promise<void> | null = null
let nextPoweredAt = 0

/** Starts a board as of the simulated time at. The latest call wins: an instance still loading is dropped. */
function powerOn(at: number, rtcMemory?: Uint8Array) {
    nextPoweredAt = at
    const load: Promise<void> = createMatrix().then(fresh => {
        if (loading !== load) return
        if (rtcMemory) fresh.HEAPU8.set(rtcMemory, fresh._rtcMemory())
        board = fresh
        poweredAt = nextPoweredAt
        savedMode = null
        booting = true
    }).finally(() => {
        if (loading === load) loading = null
    })
    loading = load
}

/** Takes the power away and gives it back. */
export function restart() {
    controls.phone = false
    powerOn(now)
}

export const boardMemoryBytes = () => board?.HEAPU8.byteLength ?? 0

function run(matrix: Matrix, since: number, flipped: boolean) {
    const [x, y, z] = gravity[controls.hang] ?? [0, 0, 0]
    matrix._setAccelerometer(controls.hang !== 'missing', x, y, z)
    matrix._setWifi(networks[controls.network], controls.phone)
    const mode = chosenMode(flipped)
    if (mode !== savedMode) matrix.ccall('setOrientationMode', null, ['string'], [mode])
    savedMode = mode

    if (booting) {
        matrix._runBoard(since)
        const state = matrix._boardState()
        if (state === 3) {
            // It restarted earlier than this frame, by the difference. >>> because millis() is unsigned
            const behind = Math.floor(since) - matrix._boardMillis() >>> 0
            const rtc = matrix._rtcMemory()
            powerOn(poweredAt + Math.floor(since) - behind, matrix.HEAPU8.slice(rtc, rtc + matrix._rtcMemorySize()))
        }
        booting = state !== 2
        status.stage = state === 1 ? 'setup' : state === 2 ? 'apps' : 'starting'
    }
    if (!booting) matrix._orient(since)

    const description = matrix.ccall('describeOrientation', 'string', [], [])!
    if (description !== described) status.orientation = JSON.parse(described = description)
}

/**
 * What the panel shows at ms: the boot screens after a restart, otherwise the apps' frame at pixels.
 * turned tells whether it's seen upside down, from how the panel hangs and what the firmware does about it.
 */
export function view(apps: Matrix, pixels: number, ms: number, flipped: boolean) {
    // Also in a hidden tab, which gets no frames, instead of catching up on hours at once
    if (loading || ms - now > 10_000) {
        poweredAt += ms - now
        nextPoweredAt += ms - now
    }
    now = ms

    const matrix = board ?? apps
    if (!loading) run(matrix, ms - poweredAt, flipped)
    const hung = controls.hang === 'upsideDown'
    if (booting) return {heap: matrix.HEAPU8, start: matrix._boardPixels(), turned: hung}
    return {heap: apps.HEAPU8, start: pixels, turned: status.orientation.upsideDown !== hung}
}
