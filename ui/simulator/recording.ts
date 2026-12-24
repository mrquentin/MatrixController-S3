// Recorded MultiViewer replies, one JSON object per line: {"t": <ms>, "response": <GraphQL reply>}
// t is when the reply arrived, on the same clock as the reply's f1LiveTimingClock.systemTime.

const MaxFileSize = 512 * 1024 * 1024
const MaxLineSize = 8 * 1024 * 1024
// How long reading may hold up the page before it gets to draw a frame
const SliceMs = 20

export interface Recording {
    name: string
    /** The file as it is: parsed, an hour of qualifying wouldn't fit in memory */
    bytes: Uint8Array
    replies: {t: number, start: number, end: number}[]
    /** From the first reply to the last, in ms */
    duration: number
}

function parseLine(bytes: Uint8Array, start: number, end: number) {
    return JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(bytes.subarray(start, end)))
}

function isObject(value: unknown): value is Record<string, unknown> {
    return typeof value === 'object' && value !== null && !Array.isArray(value)
}

/** Reads and checks a whole recording. Throws an Error that says what is wrong with the file. */
export async function readRecording(file: File): Promise<Recording> {
    if (file.size > MaxFileSize) throw new Error('This file is over 512 MB. Record a shorter session.')
    const bytes = new Uint8Array(await file.arrayBuffer())
    const replies: Recording['replies'] = []
    let resume = performance.now() + SliceMs
    for (let start = 0, line = 1; start < bytes.length; line++) {
        const newline = bytes.indexOf(10, start)
        const end = newline < 0 ? bytes.length : newline
        if (end - start > MaxLineSize) throw new Error(`Line ${line} is over 8 MB, that isn't a MultiViewer reply.`)
        let entry: unknown
        try {
            // Allow empty lines, such as one at the end
            if (bytes.subarray(start, end).some(byte => byte > 32)) entry = parseLine(bytes, start, end)
        } catch {
            throw new Error(`Line ${line} isn't valid JSON. Each line needs one {"t": …, "response": …} object.`)
        }
        if (entry !== undefined) {
            if (!isObject(entry) || typeof entry.t !== 'number' || !Number.isFinite(entry.t))
                throw new Error(`Line ${line} has no time: "t" must be a number of milliseconds.`)
            const {t, response} = entry
            if (!isObject(response) || !('data' in response || 'errors' in response))
                throw new Error(`Line ${line} has no GraphQL reply: "response" must be an object with "data" or "errors".`)
            if (replies.length && t < replies.at(-1)!.t)
                throw new Error(`Line ${line} is earlier than the line before it.`)
            replies.push({t, start, end})
        }
        start = end + 1
        if (performance.now() > resume) {
            await new Promise(resolve => setTimeout(resolve))
            resume = performance.now() + SliceMs
        }
    }
    if (!replies.length) throw new Error('This recording is empty.')
    return {name: file.name, bytes, replies, duration: replies.at(-1)!.t - replies[0].t}
}

/**
 * Answers the firmware's polls from a recording: with the newest reply at that point, counted on the
 * simulated clock from the first poll that gets through. The last reply stays once the recording is over.
 */
export function player({bytes, replies, duration}: Recording, onPosition: (ms: number) => void) {
    let startedAt: number | undefined
    return (epoch: number) => {
        startedAt ??= epoch
        const position = epoch - startedAt
        onPosition(Math.min(position, duration))
        const first = replies[0].t
        const {start, end} = replies.findLast(reply => reply.t - first <= position) ?? replies[0]
        const {response} = parseLine(bytes, start, end)
        // MultiViewer pairs its track time with systemTime. Move that to when playback started, or the
        // session clock would be off by the recording's age. GraphQL may send it as a string
        const clock = response.data?.f1LiveTimingClock
        if (clock?.systemTime) clock.systemTime = Math.round(Number(clock.systemTime) + startedAt - first)
        try {
            return JSON.stringify(response)
        } catch {
            return '' // nested too deeply to write out, and the board couldn't read it either
        }
    }
}
