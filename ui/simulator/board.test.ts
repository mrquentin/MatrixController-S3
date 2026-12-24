import jsQR from 'jsqr'
import {beforeEach, describe, expect, it, vi} from 'vitest'
import createMatrix from './generated/matrix.mjs'
import {picture} from './picture'

const WIDTH = 128
const HEIGHT = 64

let board: typeof import('./board.svelte')
let apps: Awaited<ReturnType<typeof createMatrix>>
let clock: number

// What the next module instances wait for before they're ready
let gate = Promise.resolve()
vi.mock('./generated/matrix.mjs', async original => {
    const {default: create} = await original<typeof import('./generated/matrix.mjs')>()
    return {
        default: async () => {
            const held = gate
            const matrix = await create()
            await held
            return matrix
        },
    }
})

/** Makes new instances take until the returned function is called, like a slow computer. */
function holdLoading() {
    let release = () => {}
    gate = new Promise(resolve => release = resolve)
    return release
}

function draw(ms: number, flipped = false) {
    clock = ms
    return board.view(apps, apps._frame(ms, Date.UTC(2026, 5, 1, 14, 42), 0, 1, false), ms, flipped)
}

/** One frame at ms, as someone in front of the panel sees it. */
function see(ms: number, flipped = false) {
    const {heap, start, turned} = draw(ms, flipped)
    const pixels = heap.slice(start, start + WIDTH * HEIGHT * 3)
    if (!turned) return picture(pixels)
    return picture(pixels.map((_, i) => pixels[pixels.length - 3 - i + 2 * (i % 3)]))
}

/** Runs up to ms at the page's frame rate, or another one. */
async function runTo(ms: number, stepMs = 16) {
    while (clock < ms) {
        draw(Math.min(clock + stepMs, ms))
        await board.loading
    }
    return see(ms)
}

/** The page's frames up to ms, whether a new instance is ready or not. */
function drawTo(ms: number) {
    while (clock < ms) draw(Math.min(clock + 16, ms))
}

async function restart(flipped = false) {
    board.restart()
    await board.loading
    return see(clock, flipped)
}

beforeEach(async () => {
    vi.resetModules()
    gate = Promise.resolve()
    board = await import('./board.svelte')
    apps = await createMatrix()
    apps.ccall('initPanel', null, ['string'], [JSON.stringify({active: 'clock'})])
    see(0)
})

describe('starting', () => {
    it('is only shown on request', () => {
        expect(board.status.stage).toBe('apps')
    })

    it('shows the test pattern, connecting, the address, then the apps', async () => {
        const clockFace = see(0)
        const testPattern = await restart()
        expect(testPattern).toContain('#ff0000')
        expect(await runTo(2999)).toBe(testPattern)

        await expect(await runTo(3000)).toMatchFileSnapshot('frames/boot-connecting.txt')
        const twoDots = await runTo(3400)
        expect(twoDots).not.toBe(testPattern)
        expect(await runTo(3799)).toBe(twoDots)

        await runTo(5499)
        const address = await runTo(5500)
        await expect(address).toMatchFileSnapshot('frames/boot-address.txt')
        expect(await runTo(9499)).toBe(address)
        expect(board.status.stage).toBe('starting')
        expect(await runTo(9500)).toBe(clockFace)
        expect(board.status.stage).toBe('apps')
    })

    it('shows the same at any speed, and waits while paused', async () => {
        // Just before and after the picture changes: connecting, its second dot, "No WiFi", the restart
        // into setup mode and its screen
        const changes = [3000, 3400, 5550, 7550, 10_550]
        const times = changes.flatMap(ms => [ms - 1, ms])
        board.controls.network = 'wrongPassword'
        await restart()
        const slow: string[] = []
        for (const ms of times) slow.push(await runTo(ms, 4))
        for (let i = 0; i < times.length; i += 2) expect(slow[i + 1]).not.toBe(slow[i])

        clock = 20_000
        see(clock)
        await restart()
        for (const [i, ms] of times.entries()) {
            const frame = await runTo(20_000 + ms, 160)
            expect(frame).toBe(slow[i])
            expect(see(clock)).toBe(frame)
        }
    })

    it('sleeps while the page gets no frames', async () => {
        const testPattern = await restart()
        expect(see(3_600_000)).toBe(testPattern)
        // It ran for a second of that
        expect(await runTo(3_600_000 + 1999)).toBe(testPattern)
        expect(await runTo(3_600_000 + 2000)).not.toBe(testPattern)
    })

    it('gets there with a frame every few seconds', async () => {
        await restart()
        await runTo(9 * 12_000, 12_000)
        expect(board.status.stage).toBe('starting')
        await runTo(10 * 12_000, 12_000)
        expect(board.status.stage).toBe('apps')
    })
})

describe('setup mode', () => {
    it.each([
        ['wrongPassword', 5550],
        ['notFound', 18_000],
    ] as const)('follows when the network answers %s', async (network, givesUpAt) => {
        board.controls.network = network
        const testPattern = await restart()
        const connecting = await runTo(givesUpAt - 1)
        const noWifi = await runTo(givesUpAt)
        expect(noWifi).not.toBe(connecting)
        await expect(noWifi).toMatchFileSnapshot('frames/boot-no-wifi.txt')
        expect(await runTo(givesUpAt + 1999)).toBe(noWifi)

        expect(await runTo(givesUpAt + 2000 + 16)).toBe(testPattern)
        expect(await runTo(givesUpAt + 4999)).toBe(testPattern)
        expect(board.status.stage).toBe('starting')
        await expect(await runTo(givesUpAt + 5000)).toMatchFileSnapshot('frames/boot-setup.txt')
        expect(board.status.stage).toBe('setup')
    })

    async function enterSetupMode() {
        board.controls.network = 'wrongPassword'
        await restart()
        return runTo(11_000)
    }

    it('shows a QR code that joins the setup network', async () => {
        await enterSetupMode()
        const {heap, start} = draw(clock)
        // Enlarged, like a photo of the panel: the decoder needs more than 2 pixels per module
        const scale = 4
        const photo = new Uint8ClampedArray(WIDTH * HEIGHT * scale * scale * 4)
        for (let i = 0; i < photo.length / 4; i++) {
            const x = Math.floor(i % (WIDTH * scale) / scale)
            const y = Math.floor(i / (WIDTH * scale) / scale)
            photo.set([...heap.subarray(start + (y * WIDTH + x) * 3, start + (y * WIDTH + x) * 3 + 3), 255], i * 4)
        }
        expect(jsQR(photo, WIDTH * scale, HEIGHT * scale)?.data).toBe('WIFI:T:WPA;S:Matrix-5EE;P:matrx234;;')
    })

    it('tells when a phone has joined, and left', async () => {
        const waiting = await enterSetupMode()
        board.controls.phone = true
        await expect(await runTo(clock + 300)).toMatchFileSnapshot('frames/boot-setup-joined.txt')
        board.controls.phone = false
        expect(await runTo(clock + 300)).toBe(waiting)
    })

    it('is left by a restart, which tries the saved network again', async () => {
        await enterSetupMode()
        board.controls.network = 'joins'
        await restart()
        await runTo(clock + 9500)
        expect(board.status.stage).toBe('apps')
    })

    it('tries the saved network again when nobody uses it for 3 minutes', async () => {
        const waiting = await enterSetupMode()
        board.controls.phone = true
        expect(await runTo(clock + 200_000, 100)).not.toBe(waiting)
        expect(board.status.stage).toBe('setup')

        board.controls.phone = false
        board.controls.network = 'joins'
        expect(await runTo(clock + 179_000, 100)).toBe(waiting)
        await runTo(clock + 15_000, 100)
        expect(board.status.stage).toBe('apps')
    })

    it('starts without the phone that was there before', async () => {
        const waiting = await enterSetupMode()
        board.controls.phone = true
        expect(await runTo(clock + 300)).not.toBe(waiting)
        await restart()
        expect(await runTo(clock + 11_000)).toBe(waiting)
    })
})

describe('on a slow computer', () => {
    it('shows the test pattern after loading without a single frame', async () => {
        const clockFace = see(0)
        await restart()
        const testPattern = see(0)
        expect(testPattern).not.toBe(clockFace)
        await runTo(10_000)

        board.restart()
        expect(board.status.stage).toBe('starting')
        await board.loading
        expect(see(15_000)).toBe(testPattern)
    })

    it('starts at the test pattern, however long it takes to load', async () => {
        const clockFace = see(0)
        const release = holdLoading()
        board.restart()
        drawTo(5000)
        expect(see(5000)).toBe(clockFace)
        release()
        await board.loading

        const testPattern = await runTo(5016)
        expect(testPattern).not.toBe(clockFace)
        expect(await runTo(7999)).toBe(testPattern)
        await expect(await runTo(8000)).toMatchFileSnapshot('frames/boot-connecting.txt')
    })

    it('restarts into setup mode without skipping anything', async () => {
        board.controls.network = 'wrongPassword'
        const testPattern = await restart()
        const noWifi = await runTo(7549)
        const release = holdLoading()
        // The board restarts at 7550, 10 ms before this frame
        drawTo(7560)
        drawTo(20_000)
        expect(see(20_000)).toBe(noWifi)
        release()
        await board.loading

        expect(see(20_000)).toBe(testPattern)
        expect(await runTo(20_000 + 2989)).toBe(testPattern)
        expect(await runTo(20_000 + 2990)).not.toBe(testPattern)
        expect(board.status.stage).toBe('setup')
    })

    it.each(['older', 'newer'])('obeys a Restart during the restart into setup mode, with the %s one ready first', async first => {
        board.controls.network = 'wrongPassword'
        await restart()
        await runTo(7400)
        const releaseOlder = holdLoading()
        drawTo(7600)
        const older = board.loading

        board.controls.network = 'joins'
        const releaseNewer = holdLoading()
        board.restart()
        const newer = board.loading
        expect(newer).not.toBe(older)
        if (first === 'older') {
            releaseOlder()
            await older
            drawTo(7800)
        }
        releaseNewer()
        await newer
        releaseOlder()
        await older

        const poweredAt = clock
        await runTo(poweredAt + 9499)
        expect(board.status.stage).toBe('starting')
        await runTo(poweredAt + 9500)
        expect(board.status.stage).toBe('apps')
    })
})

it('goes on when millis() starts over after 49 days', async () => {
    const boot = async (startMs: number) => {
        const matrix = await createMatrix()
        matrix._frame(startMs, 0, 0, 1, false) // sets millis()
        const pixels = matrix._boardPixels
        // The second one is 0xFFFFFFFF with the late start
        return [2999, 3999, 4000, 5499, 5500, 9499, 9500].map(ms => {
            matrix._runBoard(startMs + ms)
            const start = pixels()
            return [matrix._boardState(), picture(matrix.HEAPU8.slice(start, start + WIDTH * HEIGHT * 3))]
        })
    }
    const late = await boot(2 ** 32 - 4000)
    expect(late).toEqual(await boot(0))
    expect(late.map(([state]) => state)).toEqual([0, 0, 0, 0, 0, 0, 2])
})

describe('orientation', () => {
    it.each([10, 160])('follows the panel once it has been turned over for 400 ms, with a frame every %i ms', async stepMs => {
        const clockFace = await runTo(1000, stepMs)
        board.controls.hang = 'upsideDown'
        // The first reading after the turn is at 1100 ms, and there is one every 100 ms
        expect(await runTo(1499, stepMs)).not.toBe(clockFace)
        expect(await runTo(1500, stepMs)).toBe(clockFace)
        expect(board.status.orientation.upsideDown).toBe(true)
    })

    it('ignores a bump', async () => {
        await runTo(1000, 10)
        board.controls.hang = 'upsideDown'
        await runTo(1450, 10)
        board.controls.hang = 'upright'
        await runTo(1600, 10)
        board.controls.hang = 'upsideDown'
        await runTo(2050, 10)
        expect(board.status.orientation.upsideDown).toBe(false)
    })

    it.each(['side', 'flat', 'missing'] as const)('keeps the last one: %s', async hang => {
        board.controls.hang = hang
        await runTo(2000)
        expect(board.status.orientation.upsideDown).toBe(false)
        board.controls.hang = 'upsideDown'
        await runTo(3000)
        board.controls.hang = hang
        await runTo(5000)
        expect(board.status.orientation.upsideDown).toBe(true)
    })

    it('needs more than half a g to change', () => {
        const upsideDownAfterAMinute = (y: number) => {
            apps._setAccelerometer(true, 0, y, 0)
            apps._orient(clock += 60_000)
            return JSON.parse(apps.ccall('describeOrientation', 'string', [], [])!).upsideDown
        }
        expect(upsideDownAfterAMinute(0.5)).toBe(false)
        expect(upsideDownAfterAMinute(0.55)).toBe(true)
        expect(upsideDownAfterAMinute(-0.5)).toBe(true)
        expect(upsideDownAfterAMinute(-0.55)).toBe(false)
    })

    it('stays fixed in the Upright mode', async () => {
        const clockFace = see(0)
        board.controls.mode = 'upright'
        board.controls.hang = 'upsideDown'
        expect(await runTo(3000)).not.toBe(clockFace)
        board.controls.mode = 'auto'
        expect(see(clock)).toBe(clockFace)
    })

    it('flips at once and for good, also while paused', async () => {
        const clockFace = see(0)
        const flipped = see(0, true)
        expect(flipped).not.toBe(clockFace)
        expect(see(5000, true)).toBe(flipped)
        expect(see(5000)).toBe(clockFace)
    })

    it('starts in the saved mode', async () => {
        const upright = await restart()
        see(clock, true)
        const flipped = await restart(true)
        expect(flipped).not.toBe(upright)

        board.controls.mode = 'upright'
        board.controls.hang = 'upsideDown'
        see(clock)
        expect(await restart()).toBe(flipped)
    })

    it('only finds the sensor when starting', async () => {
        board.controls.hang = 'missing'
        await restart()
        board.controls.hang = 'upsideDown'
        await runTo(clock + 12_000)
        expect(board.status.orientation).toEqual({sensor: false, mode: 'auto', upsideDown: false})
        await restart()
        expect(board.status.orientation).toMatchObject({sensor: true, upsideDown: true, y: 1})
    })

    it('only takes a new mode once the board runs, and in setup mode after a restart', async () => {
        await restart()
        see(1000, true)
        expect(board.status.orientation.mode).toBe('auto')
        board.controls.mode = 'upright'
        await runTo(5600)
        expect(board.status.orientation.mode).toBe('upright')

        board.controls.network = 'wrongPassword'
        await restart()
        await runTo(clock + 11_000)
        board.controls.mode = 'auto'
        await runTo(clock + 1000)
        expect(board.status.orientation.mode).toBe('upright')
        await restart()
        expect(board.status.orientation.mode).toBe('auto')
    })

    it('is right from the test pattern on', async () => {
        const upright = await restart()
        clock = 20_000
        board.controls.hang = 'upsideDown'
        expect(await restart()).toBe(upright)
        expect(board.status.orientation.upsideDown).toBe(true)
        // Without a sensor the firmware can't tell
        board.controls.hang = 'missing'
        await restart()
        expect(board.status.orientation.upsideDown).toBe(false)
    })

    it('also takes 400 ms to follow while the apps take over', async () => {
        await restart()
        await runTo(9450)
        board.controls.hang = 'upsideDown'
        await runTo(9800, 10)
        expect(board.status.stage).toBe('apps')
        expect(board.status.orientation.upsideDown).toBe(false)
        await runTo(10_000, 10)
        expect(board.status.orientation.upsideDown).toBe(true)
    })

    it('carries over from the boot screens to the apps', async () => {
        await restart()
        await runTo(9000)
        board.controls.hang = 'upsideDown'
        await runTo(9600)
        board.controls.hang = 'flat'
        await runTo(12_000)
        expect(board.status.stage).toBe('apps')
        expect(board.status.orientation.upsideDown).toBe(true)
    })
})
