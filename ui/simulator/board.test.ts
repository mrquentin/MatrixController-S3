import {existsSync} from 'node:fs'
import jsQR from 'jsqr'
import {beforeEach, describe, expect, it, vi} from 'vitest'
import createMatrix from './generated/matrix.mjs'
import {picture} from './picture'

const WIDTH = 128
const HEIGHT = 64

let board: typeof import('./board.svelte')
let apps: Awaited<ReturnType<typeof createMatrix>>
let clock: number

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

async function restart() {
    board.restart()
    await board.loading
    return see(clock)
}

beforeEach(async () => {
    vi.resetModules()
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
        const times = [1000, 3700, 5400, 7000, 8600, 11_000]
        board.controls.network = 'wrongPassword'
        await restart()
        const slow = []
        for (const ms of times) slow.push(await runTo(ms, 4))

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
        expect(await runTo(3_600_000 + 2999)).toBe(testPattern)
        expect(await runTo(3_600_000 + 3000)).not.toBe(testPattern)
    })
})

// Whether this firmware goes back to the saved network by itself. It then also draws one more frame,
// 50 ms, before it gives up on a wrong password
const recovers = existsSync('../src/RestartPolicy.cpp')

describe('setup mode', () => {
    it.each([
        ['wrongPassword', recovers ? 5550 : 5500],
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

    it.runIf(recovers)('tries the saved network again when nobody uses it for 3 minutes', async () => {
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
})

describe('orientation', () => {
    it('follows the panel once it has been turned over for 400 ms', async () => {
        const clockFace = await runTo(1000, 10)
        board.controls.hang = 'upsideDown'
        // The first reading after the turn is at 1100 ms, and there is one every 100 ms
        expect(await runTo(1499, 10)).not.toBe(clockFace)
        expect(await runTo(1500, 10)).toBe(clockFace)
        expect(board.status.upsideDown).toBe(true)
    })

    it('ignores a bump', async () => {
        await runTo(1000, 10)
        board.controls.hang = 'upsideDown'
        await runTo(1450, 10)
        board.controls.hang = 'upright'
        await runTo(1600, 10)
        board.controls.hang = 'upsideDown'
        await runTo(2050, 10)
        expect(board.status.upsideDown).toBe(false)
    })

    it.each(['side', 'flat', 'missing'] as const)('keeps the last one: %s', async hang => {
        board.controls.hang = hang
        await runTo(2000)
        expect(board.status.upsideDown).toBe(false)
        board.controls.hang = 'upsideDown'
        await runTo(3000)
        board.controls.hang = hang
        await runTo(5000)
        expect(board.status.upsideDown).toBe(true)
    })

    it('needs more than half a g to change', () => {
        const verticalAfterASecond = (y: number) => {
            apps._setAccelerometer(true, 0, y, 0)
            const from = clock += 10_000
            for (let ms = from; ms <= from + 1000; ms += 100) apps._orient(ms)
            return !!apps._isUpsideDown()
        }
        expect(verticalAfterASecond(0.5)).toBe(false)
        expect(verticalAfterASecond(0.55)).toBe(true)
        expect(verticalAfterASecond(-0.5)).toBe(true)
        expect(verticalAfterASecond(-0.55)).toBe(false)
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

    it('is right from the test pattern on', async () => {
        const upright = await restart()
        clock = 20_000
        board.controls.hang = 'upsideDown'
        expect(await restart()).toBe(upright)
        expect(board.status.upsideDown).toBe(true)
        // Without a sensor the firmware can't tell
        board.controls.hang = 'missing'
        await restart()
        expect(board.status.upsideDown).toBe(false)
    })

    it('carries over from the boot screens to the apps', async () => {
        await restart()
        await runTo(9000)
        board.controls.hang = 'upsideDown'
        await runTo(9600)
        board.controls.hang = 'flat'
        await runTo(12_000)
        expect(board.status.stage).toBe('apps')
        expect(board.status.upsideDown).toBe(true)
    })
})
