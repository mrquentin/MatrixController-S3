import {describe, expect, it, vi} from 'vitest'
import {ENDPOINTS} from '$lib/config'
import type {AppsState} from '$lib/interfaces'
import createMatrix from './generated/matrix.mjs'

// The clock shows the computer's local time, so the tests need a fixed time zone, with summer time
process.env.TZ = 'America/Toronto'

const WIDTH = 128
const HEIGHT = 64
const BAND_TOP = HEIGHT - 14 // the F1 app's flag and pit lane messages
const APPS = ['clock', 'weather', 'f1', 'text']
const SETTINGS = {weather: {city: 'Montreal'}, f1: {host: 'simulator'}}

const FLAGS = {green: 1, yellow: 2, safetyCar: 4, red: 5, virtualSafetyCar: 6, vscEnding: 7}
const WEATHER = {clear: 0, cloudy: 3, rain: 61, snow: 71, storm: 95}

// Monday 1 June 2026, 10:42 in Toronto
const EPOCH = Date.UTC(2026, 5, 1, 14, 42)
const INPUTS = {ms: 0, epoch: EPOCH, weather: WEATHER.clear, flag: FLAGS.green, closed: false}

/** A panel that has just started with these saved settings. Nothing is shared between panels. */
async function start(active: string, settings: object = {}) {
    const matrix = await createMatrix()
    const saved = JSON.stringify({active, apps: {...SETTINGS, ...settings}})
    matrix.ccall('initPanel', null, ['string'], [saved])
    return {
        /** Draws one frame. Time and sample data only change through the inputs. */
        frame(inputs: Partial<typeof INPUTS> = {}) {
            const {ms, epoch, weather, flag, closed} = {...INPUTS, ...inputs}
            const pixels = matrix._frame(ms, epoch, weather, flag, closed)
            return matrix.HEAPU8.slice(pixels, pixels + WIDTH * HEIGHT * 3)
        },
        request(action: string, body: object = {}) {
            const result = matrix.ccall('requestApps', 'string', ['string', 'string'], [action, JSON.stringify(body)])
            if (!result) throw new Error('Rejected')
            return JSON.parse(result)
        },
    }
}

/** The frame as text, one character per LED and a colour legend, so that a failure shows a readable diff. */
function picture(frame: Uint8Array) {
    const colors = new Map([['#000000', '.']])
    let leds = ''
    for (let i = 0; i < frame.length; i += 3) {
        const color = '#' + Buffer.from(frame.subarray(i, i + 3)).toString('hex')
        if (!colors.has(color)) colors.set(color, String.fromCharCode(64 + colors.size))
        leds += colors.get(color)
        if (i / 3 % WIDTH === WIDTH - 1) leds += '\n'
    }
    return [...colors].map(([color, letter]) => `${letter} ${color}\n`).join('') + '\n' + leds
}

const rows = (frame: Uint8Array, from: number, to: number) => frame.slice(from * WIDTH * 3, to * WIDTH * 3)
const isBlank = (pixels: Uint8Array) => pixels.every(value => value === 0)
const countDifferent = (frames: Uint8Array[]) => new Set(frames.map(picture)).size

/** Text enters from the right. The steps are whole pixels at the default speed, 40 pixels per second. */
function scroll(panel: Awaited<ReturnType<typeof start>>, untilMs: number, fromMs = 0) {
    let frame = panel.frame({ms: fromMs})
    for (let ms = fromMs + 25; ms <= untilMs; ms += 25) frame = panel.frame({ms})
    return frame
}

describe('every app', () => {
    it.each(APPS)('%s draws the same picture for the same inputs', async app => {
        const first = scroll(await start(app), 1000)
        const second = scroll(await start(app), 1000)
        expect(isBlank(first)).toBe(false)
        expect(picture(second)).toBe(picture(first))
    })

    it('is shown when activated', async () => {
        const panel = await start('clock')
        const frames = APPS.map((id, i) => {
            panel.request('activate', {id})
            expect(panel.request('describe').active).toBe(id)
            return scroll(panel, (i + 1) * 1000, i * 1000)
        })
        expect(countDifferent(frames)).toBe(APPS.length)
    })

    it('stays when an unknown app is activated', async () => {
        const panel = await start('weather')
        expect(() => panel.request('activate', {id: 'nope'})).toThrow('Rejected')
        expect(panel.request('describe').active).toBe('weather')
    })
})

describe('clock', () => {
    it('changes with the minute, not before', async () => {
        const panel = await start('clock')
        const frame = panel.frame()
        await expect(picture(frame)).toMatchFileSnapshot('frames/clock.txt')
        expect(picture(panel.frame({ms: 59_999, epoch: EPOCH + 59_999}))).toBe(picture(frame))
        expect(picture(panel.frame({ms: 60_000, epoch: EPOCH + 60_000}))).not.toBe(picture(frame))
    })

    it('follows the time zone and its summer time', async () => {
        const panel = await start('clock', {clock: {showDate: false}})
        const summer = panel.frame({epoch: Date.UTC(2026, 6, 1, 16)})
        const winter = panel.frame({epoch: Date.UTC(2026, 0, 1, 17)})
        expect(picture(winter)).toBe(picture(summer)) // both noon
    })

    it('draws its settings', async () => {
        const settings = [{}, {use24Hour: false}, {showSeconds: true}, {showDate: false}, {timeColor: '#FF0000'}]
        const frames = await Promise.all(settings.map(async clock => (await start('clock', {clock})).frame()))
        expect(countDifferent(frames)).toBe(settings.length)
    })
})

describe('weather', () => {
    it('draws each condition differently', async () => {
        const panel = await start('weather')
        const frames = Object.values(WEATHER).map(weather => panel.frame({weather}))
        expect(countDifferent(frames)).toBe(frames.length)
    })

    it('converts to the chosen units', async () => {
        const panel = await start('weather')
        const celsius = picture(panel.frame({weather: WEATHER.snow}))
        panel.request('configure', {id: 'weather', config: {units: 'fahrenheit'}})
        const fahrenheit = picture(panel.frame({weather: WEATHER.snow}))
        expect(fahrenheit).not.toBe(celsius)
        await expect(celsius).toMatchFileSnapshot('frames/weather-snow-celsius.txt')
        await expect(fahrenheit).toMatchFileSnapshot('frames/weather-snow-fahrenheit.txt')
    })
})

describe('F1', () => {
    it('draws each flag differently', async () => {
        const frames = await Promise.all(Object.values(FLAGS).map(async flag => (await start('f1')).frame({flag})))
        expect(countDifferent(frames)).toBe(frames.length)
    })

    it('shows a new flag full screen for 5 seconds, then in the band', async () => {
        const panel = await start('f1')
        const race = panel.frame()
        const flag = FLAGS.yellow
        const fullScreen = panel.frame({ms: 1000, flag})
        await expect(picture(fullScreen)).toMatchFileSnapshot('frames/f1-yellow-full-screen.txt')
        expect(picture(panel.frame({ms: 5999, flag}))).toBe(picture(fullScreen))

        const band = panel.frame({ms: 6000, flag})
        await expect(picture(band)).toMatchFileSnapshot('frames/f1-yellow-band.txt')
        expect(rows(band, 0, BAND_TOP)).toEqual(rows(race, 0, BAND_TOP))
    })

    it('removes the green flag after 10 more seconds', async () => {
        const panel = await start('f1')
        panel.frame({flag: FLAGS.red})
        panel.frame({ms: 1000})
        expect(isBlank(rows(panel.frame({ms: 15_999}), BAND_TOP, HEIGHT))).toBe(false)
        expect(isBlank(rows(panel.frame({ms: 16_000}), BAND_TOP, HEIGHT))).toBe(true)
    })

    it('shows a pit lane closure in the band, in turns with a flag', async () => {
        const panel = await start('f1')
        const open = panel.frame()
        const closed = panel.frame({closed: true})
        await expect(picture(closed)).toMatchFileSnapshot('frames/f1-pit-lane-closed.txt')
        expect(rows(closed, 0, BAND_TOP)).toEqual(rows(open, 0, BAND_TOP))
        expect(picture(panel.frame())).toBe(picture(open))

        const both = await start('f1')
        const flagTurn = both.frame({flag: FLAGS.yellow, closed: true})
        const pitTurn = both.frame({ms: 3000, flag: FLAGS.yellow, closed: true})
        expect(picture(pitTurn)).toBe(picture(closed))
        expect(picture(flagTurn)).not.toBe(picture(closed))
    })

    it('polls every second', async () => {
        const panel = await start('f1')
        // The sample race starts lap 2 at 15 seconds
        const lap1 = panel.frame({ms: 14_500})
        expect(picture(panel.frame({ms: 15_499}))).toBe(picture(lap1))
        expect(picture(panel.frame({ms: 15_500}))).not.toBe(picture(lap1))
    })

    it('only refreshes early for its own sample data', async () => {
        const panel = await start('f1')
        const lap1 = panel.frame({ms: 14_500})
        const weather = WEATHER.snow
        expect(picture(panel.frame({ms: 15_000, weather}))).toBe(picture(lap1))
        const refreshed = panel.frame({ms: 15_001, weather, closed: true})
        expect(rows(refreshed, 0, BAND_TOP)).not.toEqual(rows(lap1, 0, BAND_TOP))
    })
})

describe('text', () => {
    it('scrolls left at the set speed', async () => {
        const panel = await start('text')
        expect(isBlank(panel.frame())).toBe(true)
        const before = scroll(panel, 2000)
        const after = scroll(panel, 3000, 2025)
        await expect(picture(after)).toMatchFileSnapshot('frames/text.txt')
        const moved = 40 * 3
        for (let y = 0; y < HEIGHT; y++) {
            expect(rows(after, y, y + 1).slice(0, -moved)).toEqual(rows(before, y, y + 1).slice(moved))
        }
    })

    it('draws a new message and color', async () => {
        const settings = [{}, {message: 'Other'}, {color: '#00FF00'}, {size: 1}, {speed: 80}]
        const frames = await Promise.all(settings.map(async text => scroll(await start('text', {text}), 1000)))
        expect(countDifferent(frames)).toBe(settings.length)
    })
})

describe('the page', () => {
    /** Loads the page's side of the simulator again, as a browser reload does. localStorage stays. */
    async function reload() {
        vi.resetModules()
        const bridge = await import('./bridge')
        await bridge.initialize()
        return bridge.apiRequest
    }

    it('keeps the settings and active app after a reload', async () => {
        const storage = new Map<string, string>()
        vi.stubGlobal('localStorage', {
            getItem: (key: string) => storage.get(key) ?? null,
            setItem: (key: string, value: string) => storage.set(key, value),
        })
        const changes = {
            clock: {use24Hour: false, timeColor: '#123456'},
            weather: {city: 'Québec', units: 'fahrenheit'},
            f1: {host: '192.168.1.20', port: 1234},
            text: {message: 'Bonjour "Matrix" \\ é', speed: 80},
        }
        let request = await reload()
        for (const [id, config] of Object.entries(changes)) {
            expect((await request(ENDPOINTS.APP_CONFIG, 'POST', {id, config})).error).toBeNull()
        }
        expect((await request(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'text'})).error).toBeNull()
        const saved = (await request<AppsState>(ENDPOINTS.APPS)).data!

        request = await reload()
        const restored = (await request<AppsState>(ENDPOINTS.APPS)).data!
        expect(restored).toEqual(saved)
        expect(restored.active).toBe('text')
        expect(Object.fromEntries(restored.apps.map(app => [app.id, app.config]))).toMatchObject(changes)
    })
})
