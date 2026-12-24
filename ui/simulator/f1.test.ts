import {readFileSync} from 'node:fs'
import {describe, expect, it} from 'vitest'
import {BAND_TOP, EPOCH, FLAGS, HEIGHT, picture, rows, start, WIDTH} from './panel'
import {player, readRecording} from './recording'

// Same order as sessions and State in simulator/F1Sessions.cpp
const SESSIONS = {race: 0, sprint: 1, practice: 2, q1: 3, q2: 4, q3: 5, sq1: 6, sq2: 7, sq3: 8, testing: 9}
const RUNNING = 1
const STATES = {beforeStart: 0, running: RUNNING, suspended: 2, playerPaused: 3, finished: 4, closed: 5, none: 6}
const LABEL_END = 15 // practice and qualifying have the session label and clock above this row

const SAMPLE = new URL('../../simulator/recordings/synthetic-qualifying.jsonl', import.meta.url)

/** The F1 app with a clock that runs, polling like the board does. */
async function startF1() {
    const {matrix, frame} = await start('f1')
    let ms = 0
    frame()
    const panel = {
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
        const panel = await startF1()
        // The firmware asks for the drivers once it knows that the session shows them
        panel.select(SESSIONS.practice)
        const first = panel.run(0)
        const second = panel.run(1000)
        expect(picture(rows(first, 20, 60))).not.toBe(picture(rows(second, 20, 60)))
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
        ['an empty file', '', /empty/],
        ['only blank lines', '\n \n', /empty/],
        ['text', 'hello', /Line 1 isn't valid JSON/],
        ['a line cut off', `{"t":0,"response":${reply}}\n{"t":1,"resp`, /Line 2 isn't valid JSON/],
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
