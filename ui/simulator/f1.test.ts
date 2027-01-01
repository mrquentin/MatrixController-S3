import {readFileSync} from 'node:fs'
import {describe, expect, it} from 'vitest'
import {BAND_TOP, EPOCH, FLAGS, HEIGHT, picture, rows, start, WIDTH} from './panel'
import {player, readRecording} from './recording'

// The countdown shows local time
process.env.TZ = 'America/Toronto'

// Same order as sessions and State in simulator/F1Sessions.cpp
const SESSIONS = {race: 0, sprint: 1, practice: 2, q1: 3, q2: 4, q3: 5, sq1: 6, sq2: 7, sq3: 8, testing: 9}
const RUNNING = 1
const STATES = {beforeStart: 0, running: RUNNING, suspended: 2, playerPaused: 3, finished: 4, closed: 5, none: 6}
const LABEL_END = 8 // practice and qualifying have the session label and clock above this row

const SAMPLE = new URL('../../simulator/recordings/synthetic-qualifying.jsonl', import.meta.url)

/** The F1 app with a clock that runs, polling like the board does. */
async function startF1() {
    const {matrix, frame} = await start('f1')
    let ms = 0
    frame()
    const panel = {
        matrix,
        /** Runs the simulated clock for this long and returns the last frame. */
        run(duration: number, inputs = {}) {
            const end = ms + duration
            for (; ms < end; ms = Math.min(end, ms + 500)) frame({ms, epoch: EPOCH + ms, ...inputs})
            return frame({ms, epoch: EPOCH + ms, ...inputs})
        },
        select(session: number, state = RUNNING) {
            matrix._selectF1Session(session, state)
        },
        play(recording: Parameters<typeof player>[0], onPosition = (_: number) => {}) {
            matrix.recordedReply = player(recording, onPosition)
            matrix._playF1Recording()
        },
    }
    return panel
}

const clock = (frame: Uint8Array) => picture(rows(frame, 0, LABEL_END))
const band = (frame: Uint8Array) => picture(rows(frame, BAND_TOP, HEIGHT))
const file = (content: string | Uint8Array<ArrayBuffer>) => new File([content], 'test.jsonl')
const sample = () => readRecording(file(new Uint8Array(readFileSync(SAMPLE))))

describe('sample sessions', () => {
    it.each(Object.entries(SESSIONS).slice(1))('%s', async (name, session) => {
        const panel = await startF1()
        panel.select(session)
        await expect(picture(panel.run(65_000))).toMatchFileSnapshot(`frames/f1-session-${name}.txt`)
    })

    it('starts with the running race', async () => {
        const untouched = await startF1()
        const chosen = await startF1()
        chosen.select(SESSIONS.race)
        expect(picture(chosen.run(20_000))).toBe(picture(untouched.run(20_000)))
    })

    it.each(['beforeStart', 'suspended', 'finished', 'none'] as const)('qualifying: %s', async state => {
        const panel = await startF1()
        panel.select(SESSIONS.q1, STATES[state])
        await expect(picture(panel.run(20_000))).toMatchFileSnapshot(`frames/f1-q1-${state}.txt`)
    })

    it.each(['race', 'sprint'] as const)('%s: laps before the start and after the end', async name => {
        const panel = await startF1()
        const frames = [STATES.beforeStart, STATES.finished, STATES.closed].map(state => {
            panel.select(SESSIONS[name], state)
            return picture(rows(panel.run(20_000), 0, BAND_TOP))
        })
        expect(frames[0]).not.toBe(frames[1]) // the first lap, then the last
        expect(frames[2]).toBe(frames[1])
    })

    it('answers only what the query asks for', async () => {
        // The firmware asks for the drivers once it knows that the session shows them
        const {matrix, frame} = await start('f1')
        matrix._setFaults(100, 0, 0, 0)
        const table = (ms: number) => picture(rows(frame({ms, epoch: EPOCH + ms}), 16, BAND_TOP))
        table(0)
        const first = table(100)
        expect(table(190)).toBe(first)
        expect(table(200)).not.toBe(first)
    })

    it.each(['paused', 'trackTime', 'systemTime'])('leaves out %s when the query does not ask for it', async field => {
        // MultiViewer's track time is behind its clock, so each field changes the time left
        const response = {data: {
            f1LiveTimingState: {
                SessionInfo: {Type: 'Qualifying', Name: 'Qualifying'}, SessionStatus: {Status: 'Started'},
                ExtrapolatedClock: {Utc: new Date(EPOCH).toISOString(), Remaining: '00:18:00', Extrapolating: true},
            },
            f1LiveTimingClock: {paused: true, trackTime: EPOCH + 60_000, systemTime: EPOCH - 30_000},
        }}
        const shown = async (clockFields: object, query?: string) => {
            const panel = await startF1()
            if (query) {
                // The app's own text, wherever it is in memory: in its package and in the running app
                const text = 'f1LiveTimingClock { paused trackTime systemTime }'
                const memory = Buffer.from(panel.matrix.HEAPU8.buffer)
                const replacement = Buffer.from(text.replace(query, '_'.repeat(query.length)))
                panel.run(0) // starts the app
                let found = 0
                for (let at = memory.indexOf(text); at >= 0; at = memory.indexOf(text, at + 1), found++) replacement.copy(memory, at)
                expect(found).toBeGreaterThan(0)
            }
            const reply = structuredClone(response)
            reply.data.f1LiveTimingClock = clockFields as typeof reply.data.f1LiveTimingClock
            panel.play(await readRecording(file(JSON.stringify({t: EPOCH, response: reply}))))
            return picture(panel.run(5000))
        }
        // Without `paused` the clock runs, and only then does systemTime count
        const all = {...response.data.f1LiveTimingClock, paused: field === 'paused'}
        const without = Object.fromEntries(Object.entries(all).filter(([name]) => name !== field))
        const expected = await shown(without)
        expect(await shown(all)).not.toBe(expected)
        expect(await shown(all, field)).toBe(expected)
    })
})

describe('race', () => {
    // See PassMs and CatchUpMs in simulator/F1Sessions.cpp
    it('shows the order, an overtake and a battle', async () => {
        const panel = await startF1()
        await expect(picture(panel.run(40_000))).toMatchFileSnapshot('frames/f1-race.txt')
        // The pass at 50 s counts once it has lasted 4 seconds
        const before = picture(panel.run(13_500))
        const overtake = picture(panel.run(1000))
        expect(overtake).not.toBe(before)
        await expect(overtake).toMatchFileSnapshot('frames/f1-overtake.txt')
        expect(picture(panel.run(4000))).toBe(overtake)
        const after = picture(rows(panel.run(1500), 0, BAND_TOP))
        expect(after).not.toBe(picture(rows(new Uint8Array(WIDTH * HEIGHT * 3), 0, BAND_TOP)))

        await expect(picture(panel.run(31_000))).toMatchFileSnapshot('frames/f1-battle.txt')
        await expect(picture(panel.run(5000))).toMatchFileSnapshot('frames/f1-battle-strip.txt')
    })

    it('leaves overtakes and battles out when they are off', async () => {
        const {matrix, frame, request} = await start('f1')
        request('configure', {id: 'f1', config: {alerts: false}})
        let header = ''
        for (let ms = 0; ms < 120_000; ms += 500) {
            const lap = 1 + Math.floor((ms - 500) / 15_000)
            const now = picture(rows(frame({ms, epoch: EPOCH + ms}), 0, 8)) + lap
            // The header only changes with the lap: nothing else ever takes the screen
            if (ms % 15_000 > 1000 && header) expect(now).toBe(header)
            header = now
        }
        expect(matrix).toBeTruthy()
    })

    it('announces the winner, then shows the final order', async () => {
        const panel = await startF1()
        panel.run(20_000)
        panel.select(SESSIONS.race, STATES.finished)
        const winner = picture(panel.run(1000))
        await expect(winner).toMatchFileSnapshot('frames/f1-finish.txt')
        expect(picture(panel.run(8000))).toBe(winner)
        await expect(picture(panel.run(3000))).toMatchFileSnapshot('frames/f1-final.txt')
    })

    it('turns the pages of a longer order', async () => {
        const {frame, request} = await start('f1')
        request('configure', {id: 'f1', config: {places: '10', screenSeconds: '15'}})
        const order = (ms: number) => picture(rows(frame({ms, epoch: EPOCH}), 22, BAND_TOP))
        order(0)
        const first = order(100)
        expect(order(14_900)).toBe(first)
        const second = order(15_000)
        expect(second).not.toBe(first)
        // The 11th isn't among the places asked for
        expect(order(29_900).split('\n').length).toBe(second.split('\n').length)
        expect(rows(frame({ms: 30_000, epoch: EPOCH}), 22, 29)).toEqual(rows(frame({ms: 30_100, epoch: EPOCH}), 22, 29))
    })
})

describe('between sessions', () => {
    const SCREENS = ['countdown', 'track', 'drivers', 'teams', 'result']

    it('shows each screen in turn', async () => {
        const panel = await startF1()
        panel.select(SESSIONS.race, STATES.none)
        panel.run(1000)
        for (const screen of SCREENS) {
            await expect(picture(panel.run(4000))).toMatchFileSnapshot(`frames/f1-between-${screen}.txt`)
            panel.run(6000)
        }
    })

    it.each(SCREENS)('leaves out %s when it is off', async screen => {
        const shown = async (config: object) => {
            const {matrix, frame, request} = await start('f1')
            request('configure', {id: 'f1', config})
            matrix._selectF1Session(0, STATES.none)
            const pictures = new Set<string>()
            // The clock stands still, so that every picture is another screen
            for (let ms = 0; ms < 100_000; ms += 5000) pictures.add(picture(frame({ms, epoch: EPOCH})))
            return pictures
        }
        const all = await shown({})
        const without = await shown({[screen]: false})
        expect(all.size).toBe(SCREENS.length)
        expect(without.size).toBe(SCREENS.length - 1)
        for (const each of without) expect(all).toContain(each)
    })

    it('has no track screen before testing', async () => {
        const shown = async (meeting: string, track: boolean) => {
            const {matrix, frame, request} = await start('f1')
            matrix.seasonReply = (url: string) => url.includes('/meetings?')
                ? JSON.stringify({status: 200, body: JSON.stringify([{meeting_key: 1, meeting_name: meeting, country_code: 'BRN'}])}) : ''
            request('configure', {id: 'f1', config: {countdown: false, drivers: false, teams: false, track}})
            matrix._selectF1Session(0, STATES.none)
            return new Set(Array.from({length: 10}, (_, i) => picture(frame({ms: i * 5000, epoch: EPOCH}))))
        }
        // Only the result is left
        expect((await shown('Pre-Season Testing', true))).toEqual(await shown('Pre-Season Testing', false))
        expect((await shown('Bahrain Grand Prix', true)).size).toBe(2)
    })

    it('goes live by itself, and comes back ten minutes after the end', async () => {
        const live = picture(rows((await startF1()).run(0), 0, 9))
        const panel = await startF1()
        panel.select(SESSIONS.race, STATES.none)
        const countdown = picture(rows(panel.run(2000), 0, 9))
        panel.select(SESSIONS.race)
        expect(picture(rows(panel.run(1000), 0, 9))).toBe(live)
        panel.select(SESSIONS.race, STATES.finished)
        const final = picture(rows(panel.run(15_000), 0, 9))
        expect(picture(rows(panel.run(580_000), 0, 9))).toBe(final)
        expect(picture(rows(panel.run(8000), 0, 9))).toBe(countdown)
    })

    it('counts down to the start, then says that it is on', async () => {
        const {matrix, frame} = await start('f1', {f1: {host: 'simulator', track: false, drivers: false, teams: false, result: false}})
        matrix._selectF1Session(0, STATES.none)
        // The sample weekend starts four days later at 17:30 UTC
        const first = Date.UTC(2026, 5, 5, 17, 30)
        frame()
        const at = (epoch: number) => picture(frame({ms: 1000, epoch}))
        expect(at(first - 1000)).not.toBe(at(first - 2000))
        const on = at(first)
        await expect(on).toMatchFileSnapshot('frames/f1-between-on-track.txt')
        expect(at(first + 3_599_000)).toBe(on)
        // Then the next one
        expect(at(first + 3_600_000)).not.toBe(on)
    })
})

describe('laps', () => {
    const lap = (frame: Uint8Array) => picture(rows(frame, 0, BAND_TOP))

    it.each([
        ['race', 'suspended'], ['race', 'playerPaused'], ['sprint', 'suspended'], ['sprint', 'playerPaused'],
    ] as const)('%s: stop and carry on where they were (%s)', async (name, state) => {
        const uninterrupted = await startF1()
        uninterrupted.select(SESSIONS[name])
        const lap1 = lap(uninterrupted.run(5000))
        const lap2 = lap(uninterrupted.run(17_000))
        const lap3 = lap(uninterrupted.run(15_000))
        expect(new Set([lap1, lap2, lap3]).size).toBe(3)

        const panel = await startF1()
        panel.select(SESSIONS[name])
        panel.run(22_000)
        panel.select(SESSIONS[name], STATES[state])
        expect(lap(panel.run(100_000))).toBe(lap2)
        panel.select(SESSIONS[name])
        expect(lap(panel.run(2000))).toBe(lap2)
        expect(lap(panel.run(13_000))).toBe(lap3)
    })

    it('start over with a session that is new, over or not started', async () => {
        const fresh = await startF1()
        fresh.select(SESSIONS.sprint)
        const lap1 = lap(fresh.run(5000))

        const panel = await startF1()
        panel.run(40_000)
        for (const before of [STATES.beforeStart, STATES.finished, STATES.closed]) {
            panel.select(SESSIONS.sprint)
            expect(lap(panel.run(5000))).toBe(lap1)
            panel.run(40_000)
            panel.select(SESSIONS.sprint, before)
            panel.run(5000)
        }
        expect(lap(panel.run(0))).not.toBe(lap1) // closed: the last lap
    })
})

describe('session clock', () => {
    it('only counts down while the session runs', async () => {
        for (const state of [STATES.beforeStart, STATES.suspended, STATES.playerPaused, STATES.finished, STATES.closed]) {
            const panel = await startF1()
            panel.select(SESSIONS.q1, state)
            const before = clock(panel.run(2000))
            expect(clock(panel.run(30_000))).toBe(before)
        }
        const panel = await startF1()
        panel.select(SESSIONS.q1)
        const seconds = Array.from({length: 30}, () => clock(panel.run(1000)))
        expect(new Set(seconds).size).toBe(30)
    })

    it.each([STATES.suspended, STATES.playerPaused])('stops and carries on where it was (status %i)', async state => {
        const uninterrupted = await startF1()
        uninterrupted.select(SESSIONS.q1)
        const at10 = clock(uninterrupted.run(10_000))
        const at20 = clock(uninterrupted.run(10_000))

        const panel = await startF1()
        panel.select(SESSIONS.q1)
        panel.run(10_000)
        panel.select(SESSIONS.q1, state)
        expect(clock(panel.run(60_000))).toBe(at10)
        panel.select(SESSIONS.q1)
        expect(clock(panel.run(10_000))).toBe(at20)
    })

    it('ends the session when the time is up', async () => {
        const finished = await startF1()
        finished.select(SESSIONS.sq3, STATES.finished)
        const panel = await startF1()
        panel.select(SESSIONS.sq3)
        const lastSecond = panel.run(8 * 60_000 - 1000)
        const over = panel.run(2000)
        expect(clock(over)).not.toBe(clock(lastSecond))
        expect(picture(over)).toBe(picture(finished.run(2000)))
    })
})

describe('playback', () => {
    it('follows the recorded flags', async () => {
        const race = await startF1()
        race.select(SESSIONS.q1) // like the recording: in a race the flags come with the lap
        race.run(1000)
        const yellow = race.run(1000, {flag: FLAGS.yellow})
        const yellowBand = band(race.run(5000, {flag: FLAGS.yellow}))
        const red = race.run(1000, {flag: FLAGS.red})

        const panel = await startF1()
        panel.play(await sample())
        panel.run(19_000)
        expect(picture(panel.run(2000))).toBe(picture(yellow))
        const withBand = panel.run(5000)
        expect(band(withBand)).toBe(yellowBand)
        // 26 of the 55 seconds are gone, 4 of them before the start
        await expect(picture(withBand)).toMatchFileSnapshot('frames/f1-playback-yellow.txt')
        await expect(picture(panel.run(2000))).toMatchFileSnapshot('frames/f1-playback-double-yellow.txt')
        expect(picture(panel.run(7000))).toBe(picture(red))
    })

    it('leaves the sample session where it was', async () => {
        for (const session of [SESSIONS.sprint, SESSIONS.q1]) {
            const uninterrupted = await startF1()
            uninterrupted.select(session)
            const expected = picture(rows(uninterrupted.run(22_000), 0, LABEL_END))

            const panel = await startF1()
            panel.select(session)
            panel.run(10_000)
            const recording = await sample()
            panel.play(recording)
            panel.run(20_000)
            panel.play(recording)
            panel.run(20_000)
            panel.select(session)
            expect(picture(rows(panel.run(12_000), 0, LABEL_END))).toBe(expected)
        }
    })

    it('stays on the last reply at the end', async () => {
        const positions: number[] = []
        const recording = await sample()
        const panel = await startF1()
        panel.play(recording, ms => positions.push(ms))
        const end = panel.run(recording.duration + 1000)
        await expect(picture(end)).toMatchFileSnapshot('frames/f1-playback-end.txt')
        expect(picture(panel.run(60_000))).toBe(picture(end))
        expect(positions[0]).toBe(0)
        expect(positions).toEqual([...positions].sort((a, b) => a - b))
        expect(positions.at(-1)).toBe(recording.duration)
    })

    it('restarts, and the simulator still has its samples', async () => {
        const recording = await sample()
        const panel = await startF1()
        panel.play(recording)
        const first = picture(panel.run(19_000))
        panel.run(100_000)
        const positions: number[] = []
        panel.play(recording, ms => positions.push(ms))
        expect(picture(panel.run(19_000))).toBe(first)
        expect(positions[0]).toBe(0)

        const other = await startF1()
        for (const each of [panel, other]) each.select(SESSIONS.q2)
        expect(picture(panel.run(20_000))).toBe(picture(other.run(20_000)))
    })

    it('carries on while the board restarts', async () => {
        const recording = await sample()
        const uninterrupted = await startF1()
        uninterrupted.play(recording)
        const expected = picture(uninterrupted.run(19_000))

        const board = await import('./board.svelte')
        const {matrix} = await start('f1')
        const see = (ms: number) => {
            const {heap, start} = board.view(matrix, matrix._frame(ms, EPOCH + ms, 0, FLAGS.green, false), ms, false)
            return picture(heap.slice(start, start + WIDTH * HEIGHT * 3))
        }
        see(0)
        matrix.recordedReply = player(recording, () => {})
        matrix._playF1Recording()
        let ms = 0
        for (; ms <= 5000; ms += 100) see(ms)
        board.restart()
        await board.loading
        const f1 = see(ms)
        expect(board.status.stage).toBe('starting')
        for (; ms < 19_000; ms += 100) see(ms)
        expect(board.status.stage).toBe('apps')
        expect(see(19_000)).toBe(expected)
        expect(f1).not.toBe(expected)
    })

    it('shows a reply without a session as the board does', async () => {
        const none = await startF1()
        none.select(SESSIONS.race, STATES.none)
        const expected = picture(none.run(1000))
        for (const response of ['{"data":{"f1LiveTimingState":null}}', '{"errors":[{"message":"no"}]}']) {
            const panel = await startF1()
            panel.play(await readRecording(file(`{"t":0,"response":${response}}`)))
            expect(picture(panel.run(1000))).toBe(expected)
        }
    })

    it('survives replies the board could not read', async () => {
        const deep = '['.repeat(1_000_000) + ']'.repeat(1_000_000)
        const recording = await readRecording(file(`{"t":0,"response":{"data":{"f1LiveTimingState":${deep}}}}`))
        const panel = await startF1()
        panel.play(recording)
        expect(() => panel.run(2000)).not.toThrow()
    })

    it.each([
        ['an object', '{"valueOf":null,"toString":null}'],
        ['a deeply nested list', '['.repeat(100_000) + ']'.repeat(100_000)],
        ['text', '"soon"'], ['empty text', '""'], ['infinite', '1e999'], ['nothing', 'null'], ['zero', '0'],
    ])('survives a systemTime that is %s', async (_, systemTime) => {
        const state = '{"SessionInfo":{"Type":"Race","Name":"Race"},"TrackStatus":{"Status":1}}'
        const recording = await readRecording(file(
            `{"t":0,"response":{"data":{"f1LiveTimingState":${state},"f1LiveTimingClock":{"systemTime":${systemTime}}}}}`))
        const panel = await startF1()
        panel.play(recording)
        expect(() => panel.run(2000)).not.toThrow()
        panel.select(SESSIONS.sprint)
        const other = await startF1()
        other.select(SESSIONS.sprint)
        expect(picture(panel.run(5000))).toBe(picture(other.run(5000)))
    })

    it('only moves a systemTime that is a number', async () => {
        const played = async (systemTime: unknown) => {
            const response = {data: {f1LiveTimingClock: {systemTime}}}
            const reply = player(await readRecording(file(JSON.stringify({t: 1000, response}))), () => {})(5000)
            return JSON.parse(reply).data.f1LiveTimingClock.systemTime
        }
        expect(await played(900)).toBe(4900)
        expect(await played('900')).toBe(4900)
        for (const other of [{valueOf: null, toString: null}, [900], true, null, 'soon', '', 0]) {
            expect(await played(other)).toEqual(other)
        }
    })

    it('never throws, whatever goes wrong', async () => {
        const recording = await readRecording(file('{"t":0,"response":{"data":{}}}'))
        expect(player(recording, () => { throw new Error('page') })(0)).toBe('')
    })

    it('answers with the newest reply', async () => {
        const times = [100, 100, 200, 350, 350, 350, 900]
        const recording = await readRecording(file(times.map((t, i) => `{"t":${t},"response":{"data":${i}}}`).join('\n')))
        const reply = player(recording, () => {})
        for (const position of [0, 99, 100, 249, 250, 251, 799, 800, 5000]) {
            const newest = times.findLastIndex(t => t - 100 <= position)
            expect(JSON.parse(reply(position)).data).toBe(newest)
        }
    })

    it('plays a reply larger than the memory WebAssembly starts with', async () => {
        const [first] = readFileSync(SAMPLE, 'utf8').split('\n')
        const entry = JSON.parse(first)
        const small = await startF1()
        small.play(await readRecording(file(JSON.stringify(entry))))
        entry.response.data.f1LiveTimingState.CarData = 'x'.repeat(7_900_000)
        const large = await startF1()
        large.play(await readRecording(file(JSON.stringify(entry))))
        expect(picture(large.run(2000))).toBe(picture(small.run(2000)))
    })
})

describe('recording files', () => {
    const reply = '{"data":{}}'

    it('accepts empty lines, Windows line ends and extra fields', async () => {
        const text = `{"t":5,"note":"x","response":${reply}}\r\n\r\n{"t":1005,"response":${reply}}\r\n`
        const recording = await readRecording(file(text))
        expect(recording.replies.map(({t}) => t)).toEqual([5, 1005])
        expect(recording.duration).toBe(1000)
    })

    it.each([
        ['cut off', '{"t":1,"resp'],
        ['cut off within a character', new Uint8Array([34, 0xc3])],
    ])('ignores a last line that was %s', async (_, end) => {
        const whole = `{"t":0,"response":${reply}}\n`
        const recording = await readRecording(new File([whole, end], 'test.jsonl'))
        expect(recording.replies.map(({t}) => t)).toEqual([0])
        await expect(readRecording(new File([whole, end, '\n'], 'test.jsonl'))).rejects.toThrow(/Line 2 isn't valid JSON/)
        await expect(readRecording(new File([end], 'test.jsonl'))).rejects.toThrow(/Line 1 isn't valid JSON/)
    })

    it.each([
        ['an empty file', '', /empty/],
        ['only blank lines', '\n \n', /empty/],
        ['text', 'hello', /Line 1 isn't valid JSON/],
        ['a line cut off in the middle', `{"t":0,"response":${reply}}\n{"t":1,"resp\n{"t":2,"response":${reply}}`,
            /Line 2 isn't valid JSON/],
        ['times too far apart', `{"t":-1e308,"response":${reply}}\n{"t":1e308,"response":${reply}}`, /too far apart/],
        ['invalid UTF-8', new Uint8Array([34, 0xff, 34]), /Line 1 isn't valid JSON/],
        ['a JSON array', `[{"t":0,"response":${reply}}]`, /Line 1 has no time/],
        ['no time', `{"response":${reply}}`, /Line 1 has no time/],
        ['a time as text', `{"t":"0","response":${reply}}`, /Line 1 has no time/],
        ['no response', '{"t":0}', /Line 1 has no GraphQL reply/],
        ['another response', '{"t":0,"response":{"hello":1}}', /Line 1 has no GraphQL reply/],
        ['time going back', `{"t":2,"response":${reply}}\n{"t":1,"response":${reply}}`, /Line 2 is earlier/],
        ['one huge line', '[' + '0,'.repeat(5_000_000), /Line 1 is over 8 MB/],
    ])('refuses %s', async (_, content, message) => {
        await expect(readRecording(file(content))).rejects.toThrow(message)
    })

    it('refuses a file that is too large without reading it', async () => {
        const huge = {name: 'huge.jsonl', size: 600 * 1024 * 1024, arrayBuffer: () => expect.unreachable()}
        await expect(readRecording(huge as unknown as File)).rejects.toThrow(/over 512 MB/)
    })
})
