import {ENDPOINTS} from "$lib/config";
import type {SystemStatus} from "$lib/interfaces";

const RETRY_MS = 2000;
// A restart soon after an update can be held for 30 seconds, and joining the WiFi again takes a while too
const GIVE_UP_MS = 120000;
// How far apart two estimates of the same start can be: answers take a moment, and uptimes are whole seconds
const SAME_START_MS = 3000;

function sleep(ms: number): Promise<void> {
    return new Promise(resolve => setTimeout(resolve, ms));
}

// The board's firmware version and when it last started, by this browser's clock. null if it doesn't answer
export async function askBoard(): Promise<{ version: string, startedAt: number } | null> {
    try {
        const response = await fetch(ENDPOINTS.SYSTEM_STATUS, { signal: AbortSignal.timeout(2000) });
        if (!response.ok) return null;
        const status: SystemStatus = await response.json();
        return { version: status.firmwareVersion, startedAt: Date.now() - status.uptimeSeconds * 1000 };
    } catch {
        return null;
    }
}

// Asks until the board has restarted, and returns its firmware version. null if it didn't in time.
// startedAt is its start before the restart: until then it still answers. Without one, any answer will do
export async function waitForBoard(startedAt?: number): Promise<string | null> {
    const giveUpAt = Date.now() + GIVE_UP_MS;
    while (Date.now() < giveUpAt) {
        const board = await askBoard();
        if (board && (startedAt === undefined || board.startedAt > startedAt + SAME_START_MS)) return board.version;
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
