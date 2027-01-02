import {writable} from 'svelte/store'
import {ENDPOINTS} from '$lib/config'
import {ledPanel} from '$lib/led'
import type {AppsState} from '$lib/interfaces'
import type {ApiResponse} from '../src/lib/api'
// The library expects it here as well, see apiRequest below
export {errorDetails} from '../src/lib/api'
import {boardMemoryBytes, view} from './board.svelte'
import createMatrix from './generated/matrix.mjs'
import {player, type Recording} from './recording'

let matrix: Awaited<ReturnType<typeof createMatrix>>
export const active = writable('')
const key = 'matrix.simulator.apps.v1'
/** False when the page may not use the browser's storage, as in the file viewers of some editors: even looking at it throws. */
export let keepsSettings = true
const initial = {active: 'clock', apps: {weather: {city: 'Montreal'}, f1: {host: 'simulator'}}}

function call(action: string, body: unknown = {}) {
    const result = matrix.ccall('requestApps', 'string', ['string', 'string'], [action, JSON.stringify(body)])
    if (!result) throw new Error(matrix.ccall('requestError', 'string', [], [])!)
    return JSON.parse(result)
}

function describe(): AppsState & {width: number, height: number} {
    return call('describe')
}

export async function initialize() {
    matrix = await createMatrix()
    let saved: string | null = null
    try {
        saved = localStorage.getItem(key)
    } catch {
        keepsSettings = false
    }
    matrix.ccall('initPanel', null, ['string'], [saved ?? JSON.stringify(initial)])
    const state = describe()
    active.set(state.active ?? '')
}

/** Simulated network and storage problems, numbered as in simulator/faults.cpp. */
export function setFaults(latency: number, weather: number, race: number, storage: number) {
    matrix._setFaults(latency, weather, race, storage)
}

/** Shows a sample F1 session, both numbers index the lists in simulator/F1Sessions.cpp. */
export function selectSession(session: number, status: number) {
    matrix._selectF1Session(session, status)
}

/** Plays a recording from its start. onPosition gets the position in ms at every poll. */
export function playRecording(recording: Recording, onPosition: (ms: number) => void) {
    matrix.recordedReply = player(recording, onPosition)
    matrix._playF1Recording()
}

export function screen(canvas: HTMLCanvasElement) {
    const {width, height} = describe()
    const show = ledPanel(canvas, width, height)
    const seen = new Uint8Array(width * height * 3)
    return (ms: number, epoch: number, weather: number, flag: number, closed: boolean, flipped: boolean, brightness: number) => {
        const {heap, start, turned} = view(matrix, matrix._frame(ms, epoch, weather, flag, closed), ms, flipped)
        for (let i = 0; i < seen.length; i++) {
            // Turned by 180°: the pixels from the last to the first, each still red, green, blue
            const from = turned ? seen.length - 3 - i + 2 * (i % 3) : i
            seen[i] = Math.round(heap[start + from] * brightness / 100)
        }
        show(seen)
    }
}

export function memoryBytes() {
    return matrix.HEAPU8.byteLength + boardMemoryBytes()
}

const CHANGES: Record<string, string> = {
    [ENDPOINTS.APP_ACTIVE]: 'activate',
    [ENDPOINTS.APP_ROTATION]: 'rotate',
    [ENDPOINTS.APP_CONFIG]: 'configure',
}

// Only this Vite target redirects the app library's requests into WebAssembly.
export async function apiRequest<T>(url: string, method = 'GET', body?: unknown): Promise<ApiResponse<T>> {
    try {
        if (url === ENDPOINTS.APPS && method === 'GET') return {data: call('describe'), error: null}
        if (url === ENDPOINTS.APP_ACTIVE && method === 'GET') {
            const now = call('active')
            active.set(now.active ?? '')
            return {data: now, error: null}
        }
        if (method !== 'POST' || !Object.hasOwn(CHANGES, url))
            throw new Error('Unsupported simulator request')
        try {
            const data = call(CHANGES[url], body)
            // Not after an error: another tab may have saved something newer meanwhile
            if (keepsSettings) localStorage.setItem(key, matrix.ccall('savedApps', 'string', [], [])!)
            return {data, error: null}
        } finally {
            // Also after an error: a change that couldn't be saved still applies until the next load
            active.set(describe().active ?? '')
        }
    } catch (error) {
        return {data: null, error: error instanceof Error ? error.message : String(error)}
    }
}
