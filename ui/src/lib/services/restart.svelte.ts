import {apiRequest} from "$lib/api";
import {ENDPOINTS} from "$lib/config";
import type {Failure} from "$lib/failures";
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
    // What to say if it runs on, for when the answer got lost and it isn't known to restart
    failure?: Failure;
}

// When the board was asked for what ends in a restart. uptime: the last one known by then, for when it may
// have restarted sooner after that than the 2 seconds it waits when a restart is asked for
export interface Moment {
    at: number;
    uptime?: typeof firmwareStore.uptime;
}

// Whether an answer comes from after the restart. askedAt is when the answer was asked for, since when the
// restart was. Going by when requests were sent rather than answered makes a late answer look too old, never
// too new. gone: the last request wasn't answered
export function hasRestarted(uptimeSeconds: unknown, askedAt: number, since: Moment, gone: boolean): boolean {
    // Without a usable uptime, all there is to go by is that the board was away
    if (typeof uptimeSeconds !== 'number' || !(uptimeSeconds >= 0)) return gone;
    if (askedAt - uptimeSeconds * 1000 > since.at) return true;
    // Too close to tell by that, but then the uptime is behind the earlier one. It's in whole seconds, and
    // the clocks differ a little
    const { uptime } = since;
    return !!uptime && uptimeSeconds + 1 < uptime.seconds + (askedAt - uptime.at) / 1000 * 0.999;
}

// Follows a restart from any page until the board is back
export class RestartStore {
    notice = $state<RestartNotice | null>(null);
    // Counts the restarts the board came back from, for pages to load its state again
    returns = $state(0);

    private misses = $state(0);
    private held = $state(0);
    private since: Moment = { at: 0 };
    private version: string | undefined;
    private watching = false;

    get phase(): 'none' | 'restarting' | 'held' | 'missing' | 'unchanged' {
        if (!this.notice) return 'none';
        if (this.misses >= MISSING_AFTER && this.notice.address) return 'missing';
        // Stays that way over a single missed answer
        if (this.held >= (this.notice.failure ? HELD_AFTER : UNCHANGED_AFTER)) return 'unchanged';
        if (this.misses > 0) return 'restarting';
        return this.held >= HELD_AFTER ? 'held' : 'restarting';
    }

    // Not the moment to ask for another restart
    get pending(): boolean {
        return this.phase === 'restarting' || this.phase === 'held';
    }

    // The notice tells why nothing loads, and everything is loaded again after it
    get away(): boolean {
        return this.pending || this.phase === 'missing';
    }

    // since: when the request was sent whose answer said that the board will restart
    expect(notice: RestartNotice, since: Moment): void {
        this.notice = notice;
        this.since = since;
        this.version = firmwareStore.current;
        this.lookAgain();
        if (!this.watching) this.watch();
    }

    // Asking never stops, this only gives the board more time before it counts as missing
    lookAgain(): void {
        this.misses = this.held = 0;
    }

    // Forgets about a restart that didn't happen
    dismiss(): void {
        if (this.phase === 'unchanged') this.notice = null;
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
            firmwareStore.seen(data.firmwareVersion, data.uptimeSeconds);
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
