import createMatrix from './generated/matrix.mjs'

type Matrix = Awaited<ReturnType<typeof createMatrix>>

/** What the accelerometer reads with the panel at rest, in g along its axes; null without a sensor. */
const readings = {
    upright: [0, -1, 0],
    upsideDown: [0, 1, 0],
    side: [1, 0, 0],
    flat: [0, 0, 1],
    missing: null,
}
const networks = {joins: 0, wrongPassword: 1, notFound: 2}

/** Set by BoardControls.svelte. The mode is the saved setting while Flip is off. */
export const controls = $state({
    hang: 'upright' as keyof typeof readings,
    mode: 'auto' as 'auto' | 'upright',
    network: 'joins' as keyof typeof networks,
    phone: false,
})
export const status = $state({
    stage: 'apps' as 'starting' | 'setup' | 'apps',
    upsideDown: false,
    /** The accelerometer's reading, null without one */
    reading: readings.upright as number[] | null,
})

// A restarted board runs in a module instance of its own, with its memory as empty as the real one's.
// Until the first restart there is only the page's instance, which starts straight in the apps.
let board: Matrix | null = null
let booting = false
/** While an instance starts, which takes real time but none of the simulated one */
export let loading: Promise<void> | null = null
// In the page's simulated time, like now
let poweredAt = 0
let now = 0
let savedMode = -1

function powerOn(at: number, rtcMemory?: Uint8Array) {
    loading ??= createMatrix().then(fresh => {
        if (rtcMemory) fresh.HEAPU8.set(rtcMemory, fresh._rtcMemory())
        board = fresh
        poweredAt = at
        savedMode = -1
        booting = true
    }).finally(() => loading = null)
}

/** Takes the power away and gives it back. */
export function restart() {
    controls.phone = false
    powerOn(now)
}

function applyControls(matrix: Matrix, flipped: boolean) {
    const reading = readings[controls.hang]
    const [x, y, z] = reading ?? [0, 0, 0]
    matrix._setAccelerometer(!!reading, x, y, z)
    matrix._setWifi(networks[controls.network], controls.phone)
    const mode = flipped ? 2 : controls.mode === 'upright' ? 1 : 0
    if (mode !== savedMode) matrix._setOrientationMode(mode)
    savedMode = mode
    status.reading = reading
}

/**
 * What the panel shows at ms: the boot screens after a restart, otherwise the apps' frame at pixels.
 * turned tells whether it's seen upside down, from how the panel hangs and what the firmware does about it.
 */
export function view(apps: Matrix, pixels: number, ms: number, flipped: boolean) {
    // A hidden tab gets no frames. The board sleeps too, instead of catching up on hours at once
    if (ms - now > 10_000) poweredAt += ms - now
    now = ms

    const matrix = board ?? apps
    applyControls(matrix, flipped)
    const hung = controls.hang === 'upsideDown'
    if (booting) {
        matrix._runBoard(ms - poweredAt)
        const state = matrix._boardState()
        if (state === 3) {
            const rtc = matrix._rtcMemory()
            powerOn(poweredAt + matrix._boardMillis(), matrix.HEAPU8.slice(rtc, rtc + matrix._rtcMemorySize()))
        }
        booting = state !== 2
        status.stage = state === 1 ? 'setup' : state === 2 ? 'apps' : 'starting'
    }
    if (booting) {
        status.upsideDown = !!matrix._isUpsideDown()
        return {heap: matrix.HEAPU8, start: matrix._boardPixels(), turned: hung}
    }
    matrix._orient(ms - poweredAt)
    status.upsideDown = !!matrix._isUpsideDown()
    return {heap: apps.HEAPU8, start: pixels, turned: status.upsideDown !== hung}
}
