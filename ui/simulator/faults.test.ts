import {readFileSync} from 'node:fs'
import {describe, expect, it, vi} from 'vitest'
import {ENDPOINTS} from '$lib/config'
import createMatrix from './generated/matrix.mjs'
import {HEIGHT, WIDTH} from './panel'
import {player, readRecording} from './recording'

// Slow and failing networks and storage. All delays are in simulated time, so nothing here waits.

const REPLY = {ok: 0, httpError: 1, timeout: 2, unreachable: 3, cityNotFound: 4, forecastUnavailable: 5, noSession: 6}
const STORAGE = {ok: 0, openFails: 1, full: 2}
const FAULTS = {latency: 0, weather: REPLY.ok, race: REPLY.ok, storage: STORAGE.ok}
const NOT_SAVED = "Applied, but couldn't be saved: it's lost when this page is reloaded"

/** A panel that has just drawn its first frame, at 0 ms, with weather and F1 set up. */
async function start(active: string, faults: Partial<typeof FAULTS> = {}) {
    const matrix = await createMatrix()
    let now = 0
    const panel = {
        matrix,
        weather: 0,
        faults(changes: Partial<typeof FAULTS> = {}) {
            const {latency, weather, race, storage} = {...FAULTS, ...changes}
            matrix._setFaults(latency, weather, race, storage)
        },
        /** Returns the answer, or the reason it was refused. */
        request(action: string, body: object) {
            const result = matrix.ccall('requestApps', 'string', ['string', 'string'], [action, JSON.stringify(body)])
            return result ? JSON.parse(result) : matrix.ccall('requestError', 'string', [], [])
        },
        show: (id: string) => panel.request('activate', {id}),
        configure: (id: string, config: object) => panel.request('configure', {id, config}),
        saved: () => matrix.ccall('savedApps', 'string', [], [])!,
        /** Draws a frame every 10 ms up to this time and returns the last one. */
        at(ms: number) {
            let pixels
            do {
                now = Math.min(now + 10, ms)
                pixels = matrix._frame(now, Date.UTC(2026, 5, 1) + now, panel.weather, 1, false)
            } while (now < ms)
            return matrix.HEAPU8.slice(pixels, pixels + WIDTH * HEIGHT * 3)
        },
        text: (ms: number) => read(panel.at(ms)),
    }
    panel.faults(faults)
    matrix.ccall('initPanel', null, ['string'],
        [JSON.stringify({active, apps: {weather: {city: 'Montreal'}, f1: {host: 'pc'}}})])
    panel.at(0)
    return panel
}

// The board's own font, to read the panel back: five columns per character, bit 0 on top
const font = readFileSync(new URL('../../src/display/Font5x7.cpp', import.meta.url), 'utf8')
const glyphs = new Map([...font.matchAll(/^ +((?:0x..,? ?){5})/gm)].map((row, i) =>
    [row[1].match(/0x../g)!.map(Number).join(), String.fromCharCode(32 + i)]))

/** The lines of small text in a frame. */
function read(frame: Uint8Array) {
    const lit = (x: number, y: number) => y < HEIGHT && frame.subarray((y * WIDTH + x) * 3, (y * WIDTH + x + 1) * 3).some(Boolean)
    const column = (x: number, y: number) => [0, 1, 2, 3, 4, 5, 6].reduce((bits, row) => bits | +lit(x, y + row) << row, 0)
    const lines = []
    for (let y = 0; y <= HEIGHT - 7; y++) {
        const columns = Array.from({length: WIDTH}, (_, x) => column(x, y))
        const found = [0, 1, 2, 3, 4, 5].flatMap(left => {
            let text = ''
            for (let x = left; x + 5 <= WIDTH; x += 6) text += glyphs.get(columns.slice(x, x + 5).join()) ?? '\n'
            return text.split('\n').map(part => part.trim())
        })
        const longest = found.reduce((a, b) => b.length > a.length ? b : a)
        if (longest.length > 3) lines.push(longest)
    }
    return lines
}

const LOADING = ['Loading weather...']
const UNAVAILABLE = ['Weather', 'unavailable']
const CONNECTING = ['Connecting to', 'MultiViewer...', 'pc:10101']
const NOT_REACHABLE = ['MultiViewer', 'not reachable', 'pc:10101']

describe('a slow network', () => {
    it('answers on the first frame by default', async () => {
        expect((await start('weather')).text(0)).toContain('Montreal')
        expect((await start('f1')).text(0)).toContain('Canadian GP')
    })

    it('leaves the loading screen on until each request has taken its delay', async () => {
        const weather = await start('weather', {latency: 500})
        expect(weather.text(0)).toEqual(LOADING)
        expect(weather.text(990)).toEqual(LOADING) // the city, then its weather
        expect(weather.text(1000)).toContain('Montreal')

        const race = await start('f1', {latency: 500})
        expect(race.text(490)).toEqual(CONNECTING)
        expect(race.text(500)).toContain('Canadian GP')
    })

    it('lets other apps run, and answers the one that was left', async () => {
        const panel = await start('weather', {latency: 1000})
        panel.at(100)
        panel.show('f1')
        expect(panel.text(1100)).toEqual(CONNECTING) // asked for in the next frame, at 110
        expect(panel.text(1110)).toContain('Canadian GP')
        panel.at(3000)
        // The job that was running when weather was left has finished, so there is no loading screen
        panel.show('weather')
        expect(panel.text(3010)).toContain('Montreal')
    })

    it('answers a request as things were when it was sent', async () => {
        const panel = await start('f1', {latency: 1000})
        panel.at(500)
        panel.faults({race: REPLY.unreachable})
        expect(panel.text(990)).toEqual(CONNECTING)
        expect(panel.text(1000)).toContain('Canadian GP')
    })

    it('drops an answer for settings that changed meanwhile, then asks again', async () => {
        const panel = await start('weather', {latency: 1000})
        panel.at(500)
        panel.configure('weather', {city: 'Paris'})
        expect(panel.text(2000)).toEqual(LOADING) // Montreal's weather lands here
        expect(panel.text(3990)).toEqual(LOADING)
        expect(panel.text(4000)).toContain('Paris')
    })

    it('draws the same frames for the same inputs', async () => {
        async function run() {
            const panel = await start('weather', {latency: 700})
            const frames = [panel.at(300)]
            panel.show('f1')
            frames.push(panel.at(900))
            panel.faults({latency: 1300, race: REPLY.httpError, weather: REPLY.timeout})
            panel.weather = 71
            frames.push(panel.at(4000))
            panel.show('weather')
            frames.push(panel.at(30_000))
            panel.faults()
            frames.push(panel.at(120_000))
            return frames
        }
        expect(await run()).toEqual(await run())
    })
})

describe('weather answers', () => {
    // 10 s is the firmware's own timeout. Without a forecast the city was still found, a second request
    it.each([
        ['an HTTP error', 200, REPLY.httpError, 200],
        ['a timeout', 200, REPLY.timeout, 10_000],
        ['a delay beyond the timeout', 60_000, REPLY.ok, 10_000],
        ['an unreachable service', 200, REPLY.unreachable, 200],
        ['no forecast', 200, REPLY.forecastUnavailable, 400],
    ])('shows %s, and tries again after a minute', async (_, latency, weather, failsAt) => {
        const panel = await start('weather', {latency, weather})
        expect(panel.text(failsAt - 10)).toEqual(LOADING)
        expect(panel.text(failsAt)).toEqual(UNAVAILABLE)
        panel.faults()
        expect(panel.text(failsAt + 59_990)).toEqual(UNAVAILABLE)
        expect(panel.text(failsAt + 60_000)).toContain('Montreal')
    })

    it('shows that the city was not found', async () => {
        const panel = await start('weather', {latency: 200, weather: REPLY.cityNotFound})
        expect(panel.text(190)).toEqual(LOADING)
        expect(panel.text(200)).toEqual(['City not found', 'Montreal'])
    })

    it('keeps the last weather when a refresh fails', async () => {
        const panel = await start('weather')
        const sunny = panel.at(0)
        panel.faults({weather: REPLY.unreachable})
        panel.weather = 71 // asks for the weather again in the next frame, at 10
        expect(panel.at(10)).toEqual(sunny)
        panel.faults()
        expect(panel.at(60_000)).toEqual(sunny)
        expect(panel.at(60_010)).not.toEqual(sunny) // tries again after a minute
    })
})

describe('MultiViewer answers', () => {
    // 3 s is the F1 app's own timeout
    it.each([
        ['an HTTP error', 200, REPLY.httpError, 200],
        ['a timeout', 200, REPLY.timeout, 3000],
        ['a delay beyond the timeout', 60_000, REPLY.ok, 3000],
        ['an unreachable PC', 200, REPLY.unreachable, 200],
    ])('shows %s, and tries again after 5 seconds', async (_, latency, race, failsAt) => {
        const panel = await start('f1', {latency, race})
        expect(panel.text(failsAt - 10)).toEqual(CONNECTING)
        expect(panel.text(failsAt)).toEqual(NOT_REACHABLE)
        panel.faults()
        expect(panel.text(failsAt + 4990)).toEqual(NOT_REACHABLE)
        expect(panel.text(failsAt + 5000)).toContain('Canadian GP')
    })

    it('shows that there is no session, until one opens', async () => {
        const panel = await start('f1', {race: REPLY.noSession})
        expect(panel.text(0)).toEqual(['No live session', 'Open live timing', 'in MultiViewer'])
        panel.faults()
        expect(panel.text(1000)).toContain('Canadian GP')
    })

    it("doesn't follow the weather service, whatever the PC is called", async () => {
        const panel = await start('f1', {weather: REPLY.unreachable})
        panel.configure('f1', {host: 'pc.open-meteo.com'})
        expect(panel.text(10)).toContain('Canadian GP')
    })

    it('keeps the race for 15 seconds without answers', async () => {
        const panel = await start('f1')
        panel.faults({race: REPLY.unreachable})
        expect(panel.text(15_000)).toContain('Canadian GP')
        expect(panel.text(21_000)).toEqual(NOT_REACHABLE)
    })
})

describe('F1 sessions and recordings', () => {
    const LAP = '1:13.127' // the fastest in the sample Q1
    const sample = async () => {
        const path = new URL('../../simulator/recordings/synthetic-qualifying.jsonl', import.meta.url)
        return readRecording(new File([readFileSync(path)], 'sample.jsonl'))
    }

    it('fail like the race, and come back', async () => {
        const panel = await start('f1')
        panel.matrix._selectF1Session(3, 1)
        expect(panel.text(2000)).toContain(LAP)
        panel.faults({race: REPLY.unreachable})
        expect(panel.text(16_000)).toContain(LAP)
        expect(panel.text(24_000)).toEqual(NOT_REACHABLE)
        panel.faults()
        expect(panel.text(31_000)).toContain(LAP)
    })

    it('answer after the network delay', async () => {
        const panel = await start('f1', {latency: 500})
        panel.at(600) // the race
        panel.matrix._selectF1Session(2, 1)
        expect(panel.text(1100)).toContain('Canadian GP') // asked for in the next frame, at 610
        expect(panel.text(1110)).toEqual(['No laps yet'])
    })

    it('play on while MultiViewer gives no answers', async () => {
        const positions: number[] = []
        const panel = await start('f1', {race: REPLY.timeout})
        panel.matrix.recordedReply = player(await sample(), ms => positions.push(ms))
        panel.matrix._playF1Recording()
        expect(panel.text(10_000)).toEqual(NOT_REACHABLE)
        expect(positions).toEqual([])

        panel.faults()
        panel.at(20_000)
        const before = positions.at(-1)!
        expect(positions[0]).toBe(0)
        panel.faults({race: REPLY.httpError})
        panel.at(30_000)
        expect(positions.at(-1)).toBe(before)
        panel.faults()
        panel.at(36_000)
        expect(positions.at(-1)).toBeGreaterThan(before + 10_000)
    })
})

describe('failing storage', () => {
    it.each(['openFails', 'full'] as const)("applies a change it can't save, and saves it once storage recovers (%s)", async fault => {
        const panel = await start('clock')
        panel.configure('weather', {city: 'Paris'})
        const saved = panel.saved()
        panel.faults({storage: STORAGE[fault]})
        expect(panel.configure('weather', {city: 'Oslo'})).toBe(NOT_SAVED)
        expect(panel.show('weather')).toBe(NOT_SAVED)
        expect(panel.text(10)).toContain('Oslo')
        expect(panel.saved()).toBe(saved)

        panel.faults()
        panel.configure('weather', {units: 'fahrenheit'})
        expect(JSON.parse(panel.saved())).toMatchObject({active: 'weather', apps: {weather: {city: 'Oslo', units: 'fahrenheit'}}})
    })

    it('loses the change when the page is loaded again', async () => {
        const storage = new Map<string, string>()
        vi.stubGlobal('localStorage', {
            getItem: (key: string) => storage.get(key) ?? null,
            setItem: (key: string, value: string) => storage.set(key, value),
        })
        async function reload() {
            vi.resetModules()
            const bridge = await import('./bridge')
            await bridge.initialize()
            return bridge
        }
        const {apiRequest, setFaults} = await reload()
        await apiRequest(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'f1'})
        setFaults(0, REPLY.ok, REPLY.ok, STORAGE.openFails)
        expect((await apiRequest(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'text'})).error).toBe(NOT_SAVED)
        expect((await apiRequest(ENDPOINTS.APPS)).data).toMatchObject({active: 'text'})
        expect((await (await reload()).apiRequest(ENDPOINTS.APPS)).data).toMatchObject({active: 'f1'})

        // Nor does a failed save undo what another tab saved
        const other = await reload()
        await apiRequest(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'weather'}) // still fails
        setFaults(0, REPLY.ok, REPLY.ok, STORAGE.ok)
        await apiRequest(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'weather'})
        other.setFaults(0, REPLY.ok, REPLY.ok, STORAGE.full)
        expect((await other.apiRequest(ENDPOINTS.APP_ACTIVE, 'POST', {id: 'text'})).error).toBe(NOT_SAVED)
        expect((await (await reload()).apiRequest(ENDPOINTS.APPS)).data).toMatchObject({active: 'weather'})
    })
})
