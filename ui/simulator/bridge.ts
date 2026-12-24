import {writable} from 'svelte/store'
import {ENDPOINTS} from '$lib/config'
import type {AppsState} from '$lib/interfaces'
import type {ApiResponse} from '../src/lib/api'
import createMatrix from './generated/matrix.mjs'

let matrix: Awaited<ReturnType<typeof createMatrix>>
export const active = writable('')
const key = 'matrix.simulator.apps.v1'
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
    matrix.ccall('initPanel', null, ['string'], [localStorage.getItem(key) ?? JSON.stringify(initial)])
    const state = describe()
    active.set(state.active ?? '')
}

/** Simulated network and storage problems, numbered as in simulator/faults.cpp. */
export function setFaults(latency: number, weather: number, race: number, storage: number) {
    matrix._setFaults(latency, weather, race, storage)
}

export function screen(canvas: HTMLCanvasElement) {
    const {width, height} = describe()
    const pitch = 10
    canvas.width = width * pitch
    canvas.height = height * pitch
    const ctx = canvas.getContext('2d', {alpha: false})!
    const pixels = new Uint8Array(width * height * 3)
    const dots = new Path2D()
    for (let i = 0; i < width * height; i++) {
        const x = (i % width + .5) * pitch
        const y = (Math.floor(i / width) + .5) * pitch
        dots.moveTo(x + 4, y)
        dots.arc(x, y, 4, 0, Math.PI * 2)
    }
    ctx.fillStyle = '#08090b'
    ctx.fillRect(0, 0, canvas.width, canvas.height)
    ctx.fillStyle = '#191b20'
    ctx.fill(dots)
    return (ms: number, epoch: number, weather: number, flag: number, closed: boolean, flipped: boolean, brightness: number) => {
        const start = matrix._frame(ms, epoch, weather, flag, closed)
        const heap = matrix.HEAPU8
        for (let i = 0; i < pixels.length; i += 3) {
            const p = start + (flipped ? pixels.length - i - 3 : i)
            const r = Math.round(heap[p] * brightness / 100)
            const g = Math.round(heap[p + 1] * brightness / 100)
            const b = Math.round(heap[p + 2] * brightness / 100)
            if (pixels[i] === r && pixels[i+1] === g && pixels[i+2] === b) continue
            pixels[i] = r
            pixels[i+1] = g
            pixels[i+2] = b
            const x = i / 3 % width * pitch
            const y = Math.floor(i / 3 / width) * pitch
            ctx.fillStyle = '#08090b'
            ctx.fillRect(x, y, pitch, pitch)
            ctx.fillStyle = r || g || b ? `rgb(${r},${g},${b})` : '#191b20'
            ctx.beginPath()
            ctx.arc(x + pitch / 2, y + pitch / 2, 4, 0, Math.PI * 2)
            ctx.fill()
        }
    }
}

// Only this Vite target redirects the app library's requests into WebAssembly.
export async function apiRequest<T>(url: string, method = 'GET', body?: unknown): Promise<ApiResponse<T>> {
    try {
        if (url === ENDPOINTS.APPS && method === 'GET') return {data: call('describe'), error: null}
        if (method !== 'POST' || ![ENDPOINTS.APP_ACTIVE, ENDPOINTS.APP_CONFIG].includes(url))
            throw new Error('Unsupported simulator request')
        try {
            return {data: call(url === ENDPOINTS.APP_ACTIVE ? 'activate' : 'configure', body), error: null}
        } finally {
            // Also after an error: a change that couldn't be saved still applies until the next load
            active.set(describe().active ?? '')
            localStorage.setItem(key, matrix.ccall('savedApps', 'string', [], [])!)
        }
    } catch (error) {
        return {data: null, error: error instanceof Error ? error.message : String(error)}
    }
}
