import {describe, expect, it, vi} from 'vitest'
import {ENDPOINTS} from '$lib/config'
import type {AppsState} from '$lib/interfaces'
import {BAND_TOP, EPOCH, FLAGS, HEIGHT, picture, rows, start, WEATHER, WIDTH} from './panel'

// The clock shows the computer's local time, so the tests need a fixed time zone, with summer time
process.env.TZ = 'America/Toronto'

const APPS = ['clock', 'countdown', 'weather', 'f1', 'text']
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

describe('countdown', () => {
    const MIDNIGHT = Date.UTC(2027, 0, 1, 5) // in Toronto
    const HOUR = 3_600_000
    type Panel = Awaited<ReturnType<typeof start>>
    const at = (panel: Panel, epoch: number) => picture(panel.frame({epoch}))
    const configure = (panel: Panel, config: object) => panel.request('configure', {id: 'countdown', config}).config

    it.each([
        ['days', -11 * 24 * HOUR - 1000], ['hours', -4 * HOUR], ['minutes', -5 * 60_000], ['seconds', -40_000],
        ['ten', -9600], ['two', -1600], ['midnight', 0], ['fireworks', 3000],
    ])('draws the %s', async (name, ms) => {
        await expect(at(await start('countdown'), MIDNIGHT + ms)).toMatchFileSnapshot(`frames/countdown-${name}.txt`)
    })

    it('changes on the second, and shows zero exactly on time', async () => {
        const panel = await start('countdown')
        const eleven = at(panel, MIDNIGHT - 11_000)
        expect(at(panel, MIDNIGHT - 10_001)).toBe(eleven)
        // The last 10 seconds have a frame around the panel, which starts whole
        const top = rows(panel.frame({epoch: MIDNIGHT - 10_000}), 0, 1)
        expect(top.every((value, i) => value === top[i % 3])).toBe(true)
        expect(isBlank(top)).toBe(false)
        // The flash lights every LED from zero on, not before
        const corner = (epoch: number) => [...panel.frame({epoch}).slice(0, 3)]
        expect(corner(MIDNIGHT - 1)).toEqual([0, 0, 0])
        expect(corner(MIDNIGHT)).toEqual([160, 160, 160])
    })

    it('moves all through the last 10 seconds', async () => {
        const panel = await start('countdown')
        const frames = Array.from({length: 100}, (_, i) => panel.frame({epoch: MIDNIGHT - 10_000 + i * 100}))
        expect(countDifferent(frames)).toBe(frames.length)
    })

    it('celebrates for an hour, then counts down to the next New Year', async () => {
        const panel = await start('countdown')
        const last = panel.frame({epoch: MIDNIGHT + HOUR - 1})
        const next = panel.frame({epoch: MIDNIGHT + HOUR})
        expect(picture(next)).not.toBe(picture(last))
        // 2027 has 365 days, less the hour that has passed: counting to its last day looks the same
        const december = await start('countdown', {countdown: {target: '2028-01-01 00:00'}})
        expect(picture(next)).toBe(at(december, MIDNIGHT + HOUR))
    })

    it('follows the wall clock, not the time since the start', async () => {
        const late = await start('countdown')
        const early = await start('countdown')
        early.frame({epoch: MIDNIGHT - 60_000})
        const inputs = {ms: 55_500, epoch: MIDNIGHT - 4500}
        expect(picture(early.frame(inputs))).toBe(picture(late.frame({...inputs, ms: 0})))
    })

    it('counts down to a chosen time, and shows only the message once its hour is over', async () => {
        const panel = await start('countdown', {countdown: {target: '2026-06-01 10:43', message: 'Go'}})
        const [before, zero] = [at(panel, EPOCH), at(panel, EPOCH + 60_000)]
        expect(before).not.toBe(zero)
        const after = at(panel, EPOCH + 60_000 + HOUR)
        expect(at(panel, EPOCH + 60_000 + 48 * HOUR)).toBe(after)
        expect(after).not.toBe(zero)
    })

    it('shows the real time when summer time skips the chosen one', async () => {
        const epoch = Date.UTC(2027, 2, 14, 6, 29) // 01:29 in Toronto, where 02:00 becomes 03:00
        const [skipped, real] = await Promise.all(['2027-03-14 02:30', '2027-03-14 03:30']
            .map(async target => at(await start('countdown', {countdown: {target}}), epoch)))
        expect(skipped).toBe(real)
    })

    it('waits for the clock to be set', async () => {
        const unset = await start('countdown')
        const alsoUnset = await start('countdown', {countdown: {target: '2027-06-01 12:00'}})
        expect(at(unset, 0)).toBe(at(alsoUnset, 0))
        expect(at(unset, 0)).not.toBe(at(unset, MIDNIGHT))
    })

    it('refuses a time that does not exist, and keeps the one it had', async () => {
        const panel = await start('countdown')
        const target = '2028-02-29 23:59'
        expect(configure(panel, {target}).target).toBe(target)
        for (const wrong of ['tomorrow', '2027-02-29 10:00', '2027-13-01 10:00', '2027-01-00 10:00', '2027-01-01 24:00',
            '2027-01-01 10:60', '2027-01-01', '2038-01-01 00:00', '2027-01-01 10:-1', '2027-1-1 1:01 x']) {
            expect(configure(panel, {target: wrong}).target, wrong).toBe(target)
        }
        expect(configure(panel, {target: ''}).target).toBe('')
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
            countdown: {target: '2030-07-14 23:00', message: 'Bonne fête', color: '#00FF80'},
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
