// Not $lib/api: the simulator swaps that for its own, but its live view talks to a real board
import {errorDetails} from './api';
import {ENDPOINTS} from './config';

export interface PanelFrame {
    width: number;
    height: number;
    // Red, green and blue bytes, row by row from the top left
    rgb: Uint8Array;
}

// Between an answer and the next request, so a slow connection isn't kept busy all the time
const PAUSE_MS = 150;
const RETRY_MS = 500;
// The board drops connections that make no progress after 5 seconds too
const TIMEOUT_MS = 5000;

/** Reads an answer of GET /api/system/panel: FrameMirror::Frame on the board */
export function decodeFrame(data: ArrayBuffer): PanelFrame {
    const header = new DataView(data);
    const width = data.byteLength >= 4 ? header.getUint16(0, true) : 0;
    const height = data.byteLength >= 4 ? header.getUint16(2, true) : 0;
    if (!width || !height || data.byteLength !== 4 + width * height * 3) {
        throw new Error("The controller's answer isn't a picture of the panel");
    }
    return {width, height, rgb: new Uint8Array(data, 4)};
}

async function fetchFrame(signal: AbortSignal): Promise<PanelFrame> {
    const response = await fetch(ENDPOINTS.PANEL, {signal, cache: 'no-store'});
    if (!response.ok) throw new Error(errorDetails(await response.text(), response.status));
    return decodeFrame(await response.arrayBuffer());
}

/** Asks the board for frames, one request at a time, until the returned function is called. Keeps
 *  trying after an error, so the picture comes back with the board. */
export function watchPanel(onFrame: (frame: PanelFrame) => void, onError: (message: string) => void): () => void {
    let stopped = false;
    let request: AbortController;
    let timer: ReturnType<typeof setTimeout>;

    async function poll() {
        request = new AbortController();
        const {signal} = request;
        timer = setTimeout(() => request.abort(), TIMEOUT_MS);
        let pause = PAUSE_MS;
        try {
            const frame = await fetchFrame(signal);
            if (!stopped) onFrame(frame);
        } catch (error) {
            pause = RETRY_MS;
            // fetch throws a TypeError without a connection, worded differently by every browser
            const unreachable = signal.aborted || error instanceof TypeError;
            if (!stopped) onError(unreachable ? "The controller doesn't answer" : (error as Error).message);
        }
        clearTimeout(timer);
        if (!stopped) timer = setTimeout(poll, pause);
    }

    poll();
    return () => {
        stopped = true;
        clearTimeout(timer);
        request.abort();
    };
}
