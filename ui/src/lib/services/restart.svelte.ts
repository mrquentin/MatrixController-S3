import {apiRequest} from "$lib/api";
import {ENDPOINTS} from "$lib/config";
import type {SystemStatus} from "$lib/interfaces";
import {firmwareStore} from "$lib/services/firmware.svelte";

const ASK_EVERY_MS = 2000;
const ANSWER_WITHIN_MS = 2000;
// These count requests rather than time, which also passes while the device sleeps or the tab is throttled.
// Unanswered in a row until the board counts as missing: one to two minutes
const MISSING_AFTER = 30;
// Answers from before the restart until that's worth telling, and until it won't happen anymore. The board
// holds a restart for up to 30 seconds after an update, and for as long as another update runs
const HELD_AFTER = 3;
const UNCHANGED_AFTER = 300;
// A round that took longer than this was interrupted. The WiFi needs a moment then, so counting starts over
const INTERRUPTED_MS = 10000;

export interface RestartNotice {
    title: string;
    message: string;
    // Where the board should turn up again, missing when it isn't expected back
    address?: string;
}

// Whether an answer comes from after the restart. askedAt is when the answer was asked for, since when the
// restart was: the board waits 2 seconds before it restarts. Going by when requests were sent rather than
// answered makes a late answer look too old, never too new. gone: the last request wasn't answered
export function hasRestarted(uptimeSeconds: unknown, askedAt: number, since: number, gone: boolean): boolean {
    // Without a usable uptime, all there is to go by is that the board was away
    if (typeof uptimeSeconds !== 'number' || !(uptimeSeconds >= 0)) return gone;
    return askedAt - uptimeSeconds * 1000 > since;
}

// Follows a restart from any page until the board is back
export class RestartStore {
    notice = $state<RestartNotice | null>(null);
    // Counts the restarts the board came back from, for pages to load its state again
    returns = $state(0);

    private misses = $state(0);
    private held = $state(0);
    private since = 0;
    private version: string | undefined;
    private watching = false;

    get phase(): 'none' | 'restarting' | 'held' | 'missing' | 'unchanged' {
        if (!this.notice) return 'none';
        if (this.misses > 0) return this.misses >= MISSING_AFTER && this.notice.address ? 'missing' : 'restarting';
        return this.held >= UNCHANGED_AFTER ? 'unchanged' : this.held >= HELD_AFTER ? 'held' : 'restarting';
    }

    // Not the moment to ask for another restart
    get pending(): boolean {
        return this.phase === 'restarting' || this.phase === 'held';
    }

    // since: when the request was sent whose answer said that the board will restart
    expect(notice: RestartNotice, since: number): void {
        this.notice = notice;
        this.since = since;
        this.version = firmwareStore.current;
        this.held = 0;
        this.lookAgain();
        if (!this.watching) this.watch();
    }

    // Asking never stops, this only gives the board more time before it counts as missing
    lookAgain(): void {
        this.misses = 0;
    }

    private async watch(): Promise<void> {
        this.watching = true;
        while (this.notice) {
            const roundStart = Date.now();
            await new Promise(resolve => setTimeout(resolve, ASK_EVERY_MS));
            const askedAt = Date.now();
            const { data } = await apiRequest<SystemStatus>(ENDPOINTS.SYSTEM_STATUS, 'GET', undefined, undefined, ANSWER_WITHIN_MS);
            if (!data) {
                this.misses = Date.now() - roundStart > INTERRUPTED_MS ? 1 : this.misses + 1;
                continue;
            }
            firmwareStore.seen(data.firmwareVersion);
            // Keeps the notice up meanwhile
            if (firmwareStore.reloading) return;
            const updated = this.version !== undefined && data.firmwareVersion !== this.version;
            if (updated || hasRestarted(data.uptimeSeconds, askedAt, this.since, this.misses > 0)) {
                this.notice = null;
                this.returns++;
            } else {
                this.misses = 0;
                this.held++;
            }
        }
        this.watching = false;
    }
}

export const restartStore = new RestartStore();
