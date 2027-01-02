// The simulated panel for the tests, without the page around it
import createMatrix from './generated/matrix.mjs'

export const WIDTH = 128
export const HEIGHT = 64
export const BAND_TOP = HEIGHT - 7 // the F1 app's flag and pit lane messages
const SETTINGS = {weather: {city: 'Montreal'}, f1: {host: 'simulator'}}

export const FLAGS = {green: 1, yellow: 2, safetyCar: 4, red: 5, virtualSafetyCar: 6, vscEnding: 7}
export const WEATHER = {clear: 0, cloudy: 3, rain: 61, snow: 71, storm: 95}

// Monday 1 June 2026, 10:42 in Toronto
export const EPOCH = Date.UTC(2026, 5, 1, 14, 42)
const INPUTS = {ms: 0, epoch: EPOCH, weather: WEATHER.clear, flag: FLAGS.green, closed: false}

/** A panel that has just started with these saved settings. Nothing is shared between panels. */
export async function start(active: string, settings: object = {}, rotation?: object) {
    const matrix = await createMatrix()
    const saved = JSON.stringify({active, apps: {...SETTINGS, ...settings}, rotation})
    matrix.ccall('initPanel', null, ['string'], [saved])
    return {
        matrix,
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
export function picture(frame: Uint8Array) {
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

export const rows = (frame: Uint8Array, from: number, to: number) => frame.slice(from * WIDTH * 3, to * WIDTH * 3)
