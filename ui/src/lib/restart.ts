import {ENDPOINTS} from "$lib/config";

const ATTEMPTS = 30;
const RETRY_MS = 2000;

function sleep(ms: number): Promise<void> {
    return new Promise(resolve => setTimeout(resolve, ms));
}

// Asks for a minute or two until the board answers, and returns its firmware version. null if it never did
export async function waitForBoard(): Promise<string | null> {
    for (let attempt = 0; attempt < ATTEMPTS; attempt++) {
        try {
            const response = await fetch(ENDPOINTS.SYSTEM_STATUS, { signal: AbortSignal.timeout(2000) });
            if (response.ok) return (await response.json()).firmwareVersion;
        } catch {
            // Still restarting
        }
        await sleep(RETRY_MS);
    }
    return null;
}

let loadedFrom: string | undefined;

// This page comes with the firmware, so other firmware needs its own page. Takes every version the board
// reports; reloads the page and returns true once it isn't the first one anymore
export function checkVersion(version: string): boolean {
    loadedFrom ??= version;
    if (version === loadedFrom) return false;
    location.reload();
    return true;
}
