import {readdirSync, readFileSync} from 'node:fs'
import path from 'node:path'
import {describe, expect, it} from 'vitest'
import {picture, start} from './panel'

// Installing, updating and removing apps, and apps that misbehave, on the firmware's own code

const REPOSITORY = 'owner/apps'
type Panel = Awaited<ReturnType<typeof start>>

const original = readFileSync(path.join(import.meta.dirname, 'generated/test.tar'))

/** The test app's package with changes to its manifest, or with another program. */
function pack(changes: object = {}, program?: Buffer) {
    const sizeAt = (offset: number) => parseInt(original.toString('latin1', offset + 124, offset + 135), 8)
    const manifestSize = sizeAt(0)
    const programAt = 512 + Math.ceil(manifestSize / 512) * 512
    const manifest = JSON.parse(original.toString('utf8', 512, 512 + manifestSize))
    const file = (from: number, data: Buffer) => {
        const header = Buffer.from(original.subarray(from, from + 512))
        header.write(data.length.toString(8).padStart(11, '0'), 124, 'latin1')
        header.write(' '.repeat(8), 148, 'latin1')
        header.write(header.reduce((sum, byte) => sum + byte, 0).toString(8).padStart(6, '0') + '\0 ', 148, 'latin1')
        return Buffer.concat([header, data, Buffer.alloc(-data.length & 511)])
    }
    const code = program ?? original.subarray(programAt + 512, programAt + 512 + sizeAt(programAt))
    return Buffer.concat([file(0, Buffer.from(JSON.stringify({...manifest, ...changes}))), file(programAt, code), Buffer.alloc(1024)])
}

function install({matrix}: Panel, data = pack(), source = REPOSITORY): string | null {
    const at = matrix._malloc(data.length)
    matrix.HEAPU8.set(data, at)
    return matrix.ccall('installApp', 'string', ['number', 'number', 'string'], [at, data.length, source]) || null
}
const remove = ({matrix}: Panel, id: string, settings = false) => matrix.ccall('removeApp', 'string', ['string', 'boolean'], [id, settings]) || null
const rollBack = ({matrix}: Panel, id: string) => matrix.ccall('rollBackApp', 'string', ['string'], [id]) || null
const list = (panel: Panel) => panel.request('describe').apps as {id: string, config: any, package?: any}[]
const app = (panel: Panel, id = 'test') => list(panel).find(app => app.id === id)
const configure = (panel: Panel, config: object, id = 'test') => panel.request('configure', {id, config}).config
const show = (panel: Panel, id = 'test') => panel.request('activate', {id})

/** Draws some frames, and returns the last. */
function run(panel: Panel, from = 0, to = from + 320) {
    let frame = panel.frame({ms: from})
    for (let ms = from + 16; ms <= to; ms += 16) frame = panel.frame({ms})
    return picture(frame)
}

describe('installing', () => {
    it('comes with the apps that used to be part of the firmware', async () => {
        const panel = await start('clock')
        expect(list(panel).map(({id}) => id)).toEqual(['clock', 'countdown', 'weather', 'f1', 'text'])
        expect(app(panel, 'clock')!.package).toBeUndefined()
        expect(app(panel, 'f1')!.package.version).toMatch(/^\d+\.\d+\.\d+$/)
    })

    it('adds an app that can be shown and set up at once', async () => {
        const panel = await start('clock')
        const clock = run(panel)
        expect(install(panel)).toBeNull()
        expect(run(panel, 400)).toBe(clock)
        show(panel)
        expect(run(panel, 800)).not.toBe(clock)
        expect(configure(panel, {url: 'x'}).url).toBe('x')
        expect(app(panel)!.package).toMatchObject({version: '1.0.0', source: REPOSITORY})
    })

    it('refuses what does not run, and keeps what was there', async () => {
        const panel = await start('clock')
        const empty = Buffer.from([0, 0x61, 0x73, 0x6d, 1, 0, 0, 0])
        const nothing = Buffer.from([...empty, 5, 3, 1, 0, 1]) // only a memory
        expect(install(panel, Buffer.from('nonsense'))).toMatch('Not an app package')
        expect(install(panel, pack({}, nothing))).toMatch("doesn't start")
        expect(install(panel, pack({}, Buffer.from('nonsense')))).toMatch('program is invalid')
        expect(install(panel, pack({}, empty))).toMatch('program is invalid')
        expect(install(panel, pack({api: '2.0'}))).toMatch('firmware')
        expect(install(panel, pack({id: 'clock'}))).toMatch('part of the firmware')
        expect(app(panel)).toBeUndefined()

        expect(install(panel)).toBeNull()
        expect(install(panel, pack({version: '1.1.0'}, nothing))).toMatch("doesn't start")
        expect(app(panel)!.package.version).toBe('1.0.0')
    })

    it('changes nothing when it cannot be saved', async () => {
        const panel = await start('clock')
        expect(install(panel)).toBeNull()
        configure(panel, {does: 'x'})
        panel.matrix._setFaults(0, 0, 0, 1)
        expect(install(panel, pack({version: '1.1.0'}))).toMatch("Couldn't be saved")
        expect(remove(panel, 'test')).toMatch("Couldn't be saved")
        expect(app(panel)).toMatchObject({config: {does: 'x'}, package: {version: '1.0.0'}})
        // Also not which app is shown, or the order
        panel.matrix._setFaults(0, 0, 0, 0)
        show(panel, 'weather')
        panel.matrix._setFaults(0, 0, 0, 1)
        expect(remove(panel, 'weather')).toMatch("Couldn't be saved")
        expect(panel.request('describe').active).toBe('weather')
        expect(list(panel).map(({id}) => id)).toEqual(['clock', 'countdown', 'weather', 'f1', 'text', 'test'])
        panel.matrix._setFaults(0, 0, 0, 0)
        expect(install(panel, pack({version: '1.1.0'}))).toBeNull()
    })
})

it('has factory packages that run', async () => {
    const folder = path.join(import.meta.dirname, '../../apps/factory')
    const files = readdirSync(folder)
    expect(files.sort()).toEqual(['countdown.tar', 'f1.tar', 'text.tar', 'weather.tar'])
    const panel = await start('clock')
    for (const file of files) expect(install(panel, readFileSync(path.join(folder, file)))).toBeNull()
})

describe('updating', () => {
    it('keeps the settings, and goes back with those from before', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {url: 'old'})
        show(panel)
        run(panel)
        expect(install(panel, pack({version: '1.1.0'}))).toBeNull()
        run(panel, 400)
        expect(app(panel)).toMatchObject({config: {url: 'old'}, package: {version: '1.1.0', previousVersion: '1.0.0'}})
        expect(panel.request('describe').active).toBe('test')
        configure(panel, {url: 'new'})
        expect(rollBack(panel, 'test')).toBeNull()
        expect(app(panel)).toMatchObject({config: {url: 'old'}, package: {version: '1.0.0'}})
        expect(rollBack(panel, 'test')).toMatch('no previous version')
    })

    it('goes back by itself when the new version keeps failing', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {does: 'abort'})
        // Not while the old one fails as well: there it has to run first
        configure(panel, {does: ''})
        show(panel)
        run(panel)
        install(panel, pack({version: '1.1.0'}))
        configure(panel, {does: 'abort'})
        run(panel, 400)
        expect(app(panel)).toMatchObject({config: {does: ''}, package: {version: '1.0.0'}})
        expect(app(panel)!.package.problem).toBeUndefined()
        expect(run(panel, 800)).toMatch('A')
    })

    it('does not go back any more once it ran for a minute', async () => {
        const panel = await start('clock')
        install(panel)
        install(panel, pack({version: '1.1.0'}))
        show(panel)
        run(panel, 0, 61_000)
        configure(panel, {does: 'abort'})
        run(panel, 62_000)
        expect(app(panel)!.package).toMatchObject({version: '1.1.0', problem: expect.any(String)})
    })

    it('does not pass settings on to an app from somewhere else', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {url: 'secret'})
        expect(install(panel, pack(), 'someone/else')).toBeNull()
        expect(app(panel)).toMatchObject({config: {url: ''}, package: {source: 'someone/else'}})
        expect(app(panel)!.package.previousVersion).toBeUndefined()
    })
})

describe('trusting an app', () => {
    it('takes a minute on the panel, not just in memory', async () => {
        const panel = await start('clock')
        install(panel)
        install(panel, pack({version: '1.1.0'}))
        // Loads it, without showing it
        configure(panel, {url: ''})
        run(panel, 0, 61_000)
        show(panel)
        panel.frame({ms: 62_000})
        configure(panel, {does: 'abort'})
        run(panel, 62_016)
        expect(app(panel)!.package.version).toBe('1.0.0')
    })
})

describe('removing', () => {
    it('shows the clock instead, and keeps the settings for the same source', async () => {
        const panel = await start('clock')
        const clock = run(panel)
        install(panel)
        configure(panel, {url: 'mine'})
        show(panel)
        run(panel, 400)
        expect(remove(panel, 'test')).toBeNull()
        expect(app(panel)).toBeUndefined()
        expect(run(panel, 800)).toBe(clock)
        install(panel)
        expect(app(panel)!.config.url).toBe('mine')
        remove(panel, 'test')
        install(panel, pack(), 'someone/else')
        expect(app(panel)!.config.url).toBe('')
    })

    it('forgets the settings when asked to', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {url: 'mine'})
        expect(remove(panel, 'test', true)).toBeNull()
        install(panel)
        expect(app(panel)!.config.url).toBe('')
    })

    it('works for every app but the clock', async () => {
        const panel = await start('f1')
        for (const id of ['countdown', 'weather', 'f1', 'text']) expect(remove(panel, id)).toBeNull()
        expect(remove(panel, 'clock')).toMatch('part of the firmware')
        expect(remove(panel, 'nope')).toMatch('unknown app')
        expect(list(panel).map(({id}) => id)).toEqual(['clock'])
        expect(run(panel)).toMatch('A')
    })
})

describe('an app that misbehaves', () => {
    it.each(['loop', 'draw forever', 'copy forever', 'recurse', 'null', 'allocate', 'abort'])('is stopped: %s', async does => {
        const panel = await start('clock')
        const clock = run(panel)
        install(panel)
        configure(panel, {does})
        show(panel)
        const stopped = run(panel, 400)
        expect(app(panel)!.package.problem).toBeTruthy()
        expect(stopped).not.toBe(clock)
        // The rest carries on
        expect(run(panel, 800)).toBe(stopped)
        show(panel, 'clock')
        expect(run(panel, 1200)).toBe(clock)
        // Showing it again gives it another chance
        show(panel)
        expect(app(panel)!.package.problem).toBeUndefined()
        run(panel, 1600)
        expect(app(panel)!.package.problem).toBeTruthy()
    })

    it('runs until it fails, whatever it is set to', async () => {
        const panel = await start('clock')
        install(panel)
        show(panel)
        const usual = run(panel, 200)
        // Fails twice in the past, so to say, and then works
        configure(panel, {does: 'abort early'})
        expect(picture(panel.frame({ms: 616}))).toBe(usual)
        expect(app(panel)!.package.problem).toBeUndefined()
        panel.frame({ms: 50})
        expect(app(panel)!.package.problem).toBeTruthy()
    })

    it('that hangs on a setting does not get to keep it', async () => {
        const panel = await start('clock')
        install(panel)
        expect(() => configure(panel, {does: 'loop in settings'})).toThrow()
        expect(app(panel)!.config.does).toBe('')
        expect(configure(panel, {does: 'fine'}).does).toBe('fine')
    })

    it('works again once the setting that stopped it is corrected', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {does: 'abort', url: 'kept'})
        show(panel)
        run(panel)
        expect(app(panel)!.package.problem).toBeTruthy()
        // Not with one that stops it as well
        expect(() => configure(panel, {does: 'loop in settings'})).toThrow()
        expect(app(panel)).toMatchObject({config: {does: 'abort'}, package: {problem: expect.any(String)}})
        expect(configure(panel, {does: ''})).toMatchObject({does: '', url: 'kept'})
        run(panel, 400)
        expect(app(panel)!.package.problem).toBeUndefined()
    })

    it('is stopped when it asks for too much at once', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {does: 'ask forever'})
        show(panel)
        run(panel)
        expect(app(panel)!.package.problem).toMatch('too many requests')
    })

    it('draws nothing by drawing far away', async () => {
        const panel = await start('clock')
        install(panel)
        show(panel)
        const usual = run(panel)
        configure(panel, {does: 'draw far away'})
        run(panel, 400)
        expect(app(panel)!.package.problem).toBeUndefined()
        expect(usual).toMatch('A')
    })
})

describe('the rotation', () => {
    it('skips an app that has stopped, and takes it back once it works again', async () => {
        const panel = await start('clock')
        install(panel)
        configure(panel, {does: 'abort'})
        const active = () => panel.request('active').active
        panel.request('rotate', {enabled: true, apps: ['clock', 'test', 'text'].map(id => ({id, seconds: 5}))})
        run(panel, 0, 5100)
        expect(app(panel)!.package.problem).toBeTruthy()
        expect(active()).toBe('text')
        run(panel, 5100, 10_200)
        expect(active()).toBe('clock')
        run(panel, 10_200, 15_400)
        expect(active()).toBe('text')
        configure(panel, {does: ''})
        run(panel, 15_400, 25_800)
        expect(active()).toBe('test')
    })
})

describe('the network', () => {
    /** What the app is told when it asks for this address. */
    async function ask(url: string, host = '') {
        const panel = await start('clock')
        install(panel)
        const blank = (show(panel), run(panel))
        configure(panel, {url, host})
        show(panel, 'clock')
        run(panel, 400)
        show(panel)
        const answer = run(panel, 800)
        expect(app(panel)!.package.problem).toBeUndefined()
        expect(answer).not.toBe(blank)
        return answer
    }

    it('only answers for the hosts that the package lists', async () => {
        const allowed = await ask('https://api.open-meteo.com/v1/forecast')
        const refused = await ask('https://example.com/')
        expect(allowed).not.toBe(refused)
        for (const url of ['http://api.open-meteo.com/', 'https://api.open-meteo.com@example.com/', 'http://192.168.1.1/', 'nonsense'])
            expect(await ask(url)).toBe(refused)
        // One that the user typed in
        expect(await ask('http://192.168.1.1/', '192.168.1.1')).not.toBe(refused)
        expect(await ask('http://192.168.1.2/', '192.168.1.1')).toBe(refused)
    })

    it('does not let an app choose the address on the local network', async () => {
        const panel = await start('clock')
        install(panel)
        expect(() => configure(panel, {does: 'own host'})).toThrow()
        expect(app(panel)!.config.host).toBe('')
        // Not even by leaving something out of what was typed
        expect(() => configure(panel, {does: 'own host', host: '192.168.1.100'})).toThrow()
        expect(app(panel)!.config.host).toBe('')
        expect(configure(panel, {does: '', host: '192.168.1.100'}).host).toBe('192.168.1.100')
    })
})
