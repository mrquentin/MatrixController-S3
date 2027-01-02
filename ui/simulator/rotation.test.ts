import {describe, expect, it} from 'vitest'
import {start} from './panel'

// Apps taking turns on the panel, on the firmware's own code

type Panel = Awaited<ReturnType<typeof start>>
const turns = (...apps: [id: string, seconds: number][]) => apps.map(([id, seconds]) => ({id, seconds}))
const rotation = (...apps: [id: string, seconds: number][]) => ({enabled: true, apps: turns(...apps)})
const state = (panel: Panel) => panel.request('describe').rotation
const set = (panel: Panel, changes: object) => panel.request('rotate', changes)

/** Which app is on the panel at ms. */
function at(panel: Panel, ms: number) {
    panel.frame({ms})
    return panel.request('active').active
}
/** Every app that gets a turn until then, with the second it began, from a frame every half second. */
function follow(panel: Panel, untilMs: number, fromMs = 0) {
    const seen: [string, number][] = []
    for (let ms = fromMs; ms <= untilMs; ms += 500) {
        const active = at(panel, ms)
        if (seen.at(-1)?.[0] !== active) seen.push([active, ms / 1000])
    }
    return seen
}

describe('the rotation', () => {
    it('shows each app for its time, in order, again and again', async () => {
        const panel = await start('clock', {}, rotation(['clock', 10], ['text', 5], ['weather', 20]))
        expect(follow(panel, 47_000)).toEqual([['clock', 0], ['text', 10], ['weather', 15], ['clock', 35], ['text', 45]])
    })

    it('begins with the first app when another one was on the panel', async () => {
        const panel = await start('f1', {}, rotation(['text', 5], ['clock', 5]))
        expect(at(panel, 0)).toBe('text')
    })

    it('goes on after a restart', async () => {
        const panel = await start('clock')
        set(panel, {...rotation(['text', 5], ['clock', 7])})
        const saved = JSON.parse(panel.matrix.ccall('savedApps', 'string', [], [])!)
        expect(saved.rotation).toEqual(rotation(['text', 5], ['clock', 7]))
        const restarted = await start(saved.active, {}, saved.rotation)
        expect(state(restarted)).toEqual(saved.rotation)
        expect(at(restarted, 0)).toBe('clock')
        expect(at(restarted, 7000)).toBe('text')
    })

    it('does not write to the flash for a turn', async () => {
        const panel = await start('clock')
        set(panel, rotation(['clock', 5], ['text', 5]))
        const saved = () => panel.matrix.ccall('savedApps', 'string', [], [])
        const before = saved()
        expect(at(panel, 0) + at(panel, 5000)).toBe('clocktext')
        expect(saved()).toBe(before)
    })

    it('ends when an app is shown, and keeps the list', async () => {
        const panel = await start('clock', {}, rotation(['clock', 5], ['text', 5]))
        at(panel, 0)
        panel.request('activate', {id: 'weather'})
        expect(follow(panel, 20_000)).toEqual([['weather', 0]])
        expect(state(panel)).toEqual({enabled: false, apps: turns(['clock', 5], ['text', 5])})
    })

    it('gives the app on the panel a whole turn when it starts', async () => {
        const panel = await start('text')
        set(panel, {apps: turns(['clock', 5], ['text', 5])})
        expect(at(panel, 60_000)).toBe('text')
        set(panel, {enabled: true})
        expect(follow(panel, 66_000, 60_000)).toEqual([['text', 60], ['clock', 65]])
        set(panel, {enabled: false})
        expect(at(panel, 90_000)).toBe('clock')
    })

    it('corrects what it is given', async () => {
        const panel = await start('clock')
        const apps = [{id: 'clock', seconds: 1}, {id: 'nope', seconds: 9}, {id: 'text', seconds: 99_999}, {id: 'clock', seconds: 9}, {id: 'f1'}, 'text']
        expect(set(panel, {apps})).toEqual({enabled: false, apps: turns(['clock', 5], ['text', 3600], ['f1', 30])})
        expect(set(panel, {enabled: true, apps: turns(['text', 5])})).toEqual({enabled: false, apps: turns(['text', 5])})
        expect(set(panel, {enabled: true})).toMatchObject({enabled: false})
    })

    it('goes on without an app that is removed, as long as there are two', async () => {
        const panel = await start('weather', {}, rotation(['weather', 5], ['text', 5], ['f1', 5]))
        const remove = (id: string) => expect(panel.matrix.ccall('removeApp', 'string', ['string', 'boolean'], [id, false]) || null).toBeNull()
        at(panel, 0)
        remove('weather')
        expect(at(panel, 16)).toBe('text')
        expect(state(panel)).toEqual(rotation(['text', 5], ['f1', 5]))
        remove('text')
        expect(state(panel)).toEqual({enabled: false, apps: turns(['f1', 5])})
    })

    it('survives millis() starting over', async () => {
        const panel = await start('clock', {}, rotation(['clock', 5], ['text', 5]))
        expect(at(panel, 2 ** 32 - 2000)).toBe('clock')
        expect(at(panel, 2999)).toBe('clock')
        expect(at(panel, 3000)).toBe('text')
    })
})
