import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';

const NOTICE = { title: 'Restarting', message: '', address: 'http://matrixcontroller.local' };

let restartStore: typeof import('../src/lib/services/restart.svelte')['restartStore'];
let hasRestarted: typeof import('../src/lib/services/restart.svelte')['hasRestarted'];
let firmwareStore: typeof import('../src/lib/services/firmware.svelte')['firmwareStore'];
let trackEdits: typeof import('../src/lib/services/firmware.svelte')['trackEdits'];
let reload: ReturnType<typeof vi.fn>;

// A board that has been up for a while. Answers take latency ms, half of it each way, and its uptime is
// in whole seconds like the real one's
class Board {
    startedAt: number;
    version = 'v1.0.0';
    latency = 100;
    // From and to when it doesn't answer
    away = [Infinity, Infinity];
    asked = 0;
    usesUptime = true;

    constructor(uptimeSeconds: number) {
        this.startedAt = Date.now() - uptimeSeconds * 1000;
        vi.stubGlobal('fetch', (_url: string, options: RequestInit) => this.answer(options.signal!));
    }

    // Goes down in some seconds, and is on the network again 8 seconds after that
    restartIn(seconds: number, version = this.version) {
        const downAt = Date.now() + seconds * 1000;
        this.away = [downAt, downAt + 8000];
        setTimeout(() => { this.startedAt = downAt; this.version = version; }, seconds * 1000);
    }

    private async answer(signal: AbortSignal): Promise<Response> {
        this.asked++;
        const trip = () => new Promise<void>((resolve, reject) => {
            setTimeout(resolve, this.latency / 2);
            signal.addEventListener('abort', () => reject(signal.reason));
        });
        await trip();
        if (Date.now() >= this.away[0] && Date.now() < this.away[1]) throw new TypeError('Failed to fetch');
        const uptimeSeconds = this.usesUptime ? Math.floor((Date.now() - this.startedAt) / 1000) : undefined;
        const body = JSON.stringify({ firmwareVersion: this.version, uptimeSeconds });
        await trip();
        return new Response(body);
    }
}

const seconds = (count: number) => vi.advanceTimersByTimeAsync(count * 1000);

// Seconds until the notice is gone
async function untilBack(limit = 1000): Promise<number> {
    const from = Date.now();
    while (restartStore.notice && Date.now() - from < limit * 1000) await seconds(1);
    return (Date.now() - from) / 1000;
}

beforeEach(async () => {
    vi.useFakeTimers();
    vi.setSystemTime('2026-01-01T00:00:00.700Z');
    vi.resetModules();
    ({ restartStore, hasRestarted } = await import('../src/lib/services/restart.svelte'));
    ({ firmwareStore, trackEdits } = await import('../src/lib/services/firmware.svelte'));
    reload = vi.fn();
    vi.stubGlobal('location', { reload });
    firmwareStore.seen('v1.0.0');
});

afterEach(() => {
    restartStore.notice = null;
    vi.useRealTimers();
    vi.unstubAllGlobals();
});

describe('hasRestarted', () => {
    it('goes by the uptime, in whole seconds', () => {
        const since = { at: 1_000_000 };
        // Up since 1 second before the request, and since 2 seconds after it
        expect(hasRestarted(10, since.at + 9_999, since, false)).toBe(false);
        expect(hasRestarted(10, since.at + 12_000, since, false)).toBe(true);
    });

    // Uptimes are cut to whole seconds, and every answer may take a while on its way
    const uptimeAt = (time: number, bootedAt: number) => Math.floor((time - bootedAt) / 1000);

    it('sees a restart right after the request by an earlier uptime', () => {
        for (let into = 0; into < 1000; into += 90) for (const trip of [20, 1900]) for (const before of [3_000, 86_400_000]) {
            const bootedAt = 1_000_000 + into;
            const at = bootedAt + before + 5_000;
            const since = { at, uptime: { seconds: uptimeAt(bootedAt + before, bootedAt), at: bootedAt + before } };
            const again = at + 100;
            for (const askedAt of [again + 8_000, again + 60_000]) {
                expect(hasRestarted(uptimeAt(askedAt + trip, again), askedAt, since, false)).toBe(true);
            }
        }
    });

    it('is never fooled by an earlier uptime while the board runs on', () => {
        for (let into = 0; into < 1000; into += 90) for (const trip of [0, 20, 1900]) for (const later of [2_000, 30_000, 86_400_000]) {
            const bootedAt = 1_000_000 + into;
            const seen = 1_007_000;
            // The board's clock runs a little slow
            const drift = later / 2e4;
            const since = { at: seen + 1_000, uptime: { seconds: uptimeAt(seen, bootedAt), at: seen + trip } };
            const askedAt = seen + trip + later;
            expect(hasRestarted(uptimeAt(askedAt - drift, bootedAt), askedAt, since, true)).toBe(false);
        }
    });

    it('goes by the board having been away without a usable uptime', () => {
        for (const uptime of [undefined, null, NaN, -1, '5']) {
            expect(hasRestarted(uptime, 10_000, { at: 0 }, false)).toBe(false);
            expect(hasRestarted(uptime, 10_000, { at: 0 }, true)).toBe(true);
        }
    });
});

describe('RestartStore', () => {
    it.each([
        { name: 'at once', hold: 2, uptime: 86400, latency: 100 },
        { name: 'at once, right after its last start', hold: 2, uptime: 3, latency: 100 },
        { name: 'at once, over a weak connection', hold: 2, uptime: 86400, latency: 1500 },
        { name: 'held right after an update', hold: 25, uptime: 5, latency: 1500 },
        { name: 'held for more than two minutes by another update', hold: 170, uptime: 600, latency: 100 },
    ])('waits for a restart $name', async ({ hold, uptime, latency }) => {
        const board = new Board(uptime);
        board.latency = latency;
        restartStore.expect(NOTICE, { at: Date.now() });
        board.restartIn(hold);
        await seconds(Math.min(hold + 7, 24));
        expect(restartStore.phase).toBe(hold > 20 ? 'held' : 'restarting');
        expect(restartStore.pending).toBe(true);
        const back = Math.min(hold + 7, 24) + await untilBack();
        expect(back).toBeGreaterThanOrEqual(hold + 8);
        expect(back).toBeLessThanOrEqual(hold + 13);
        expect(restartStore.returns).toBe(1);
        expect(reload).not.toHaveBeenCalled();
    });

    it('says when the board is missing, and notices when it turns up by itself', async () => {
        const board = new Board(100);
        board.away = [Date.now() + 2000, Date.now() + 600_000];
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(50);
        expect(restartStore.phase).toBe('restarting');
        await seconds(40);
        expect(restartStore.phase).toBe('missing');
        expect(restartStore.pending).toBe(false);

        restartStore.lookAgain();
        expect(restartStore.phase).toBe('restarting');
        await seconds(90);
        expect(restartStore.phase).toBe('missing');

        board.startedAt = Date.now();
        board.away = [Infinity, Infinity];
        expect(await untilBack()).toBeLessThanOrEqual(5);
    });

    it('doesn\'t call the board missing when it isn\'t expected back', async () => {
        const board = new Board(100);
        board.away = [0, Infinity];
        restartStore.expect({ title: 'WiFi forgotten', message: '' }, { at: Date.now() });
        await seconds(600);
        expect(restartStore.phase).toBe('restarting');
    });

    it('gives the board several more tries after the device slept', async () => {
        const board = new Board(100);
        board.away = [Date.now(), Infinity];
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(55);
        expect(restartStore.phase).toBe('restarting');

        // Asleep for an hour. The WiFi isn't back yet for the first tries after that
        vi.setSystemTime(Date.now() + 3600_000);
        await seconds(20);
        expect(restartStore.phase).toBe('restarting');
        board.startedAt = Date.now() - 3000_000;
        board.away = [Infinity, Infinity];
        expect(await untilBack()).toBeLessThanOrEqual(5);
    });

    it('isn\'t fooled by an answer from before the restart that the device slept on', async () => {
        const board = new Board(100);
        board.latency = 1000;
        restartStore.expect(NOTICE, { at: Date.now() });
        // While the answer is on its way
        await seconds(2.7);
        vi.setSystemTime(Date.now() + 3600_000);
        board.startedAt += 3600_000;
        await seconds(0.5);
        expect(restartStore.notice).not.toBeNull();
    });

    it('never gives up while the tab is throttled to one timer a minute', async () => {
        const board = new Board(100);
        board.away = [Date.now(), Infinity];
        const timeout = setTimeout;
        vi.stubGlobal('setTimeout', (callback: () => void, ms: number) => timeout(callback, Math.max(ms, 60_000)));
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(3 * 3600);
        expect(board.asked).toBeGreaterThan(50);
        expect(restartStore.phase).toBe('restarting');
    });

    it('survives losing the first answer', async () => {
        const board = new Board(100);
        board.away = [Date.now() + 1000, Date.now() + 3000];
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(12);
        // That was the connection, not a restart
        expect(restartStore.phase).toBe('held');
    });

    it('stops blocking a board that never restarts', async () => {
        new Board(100);
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(300);
        expect(restartStore.phase).toBe('held');
        await seconds(600);
        expect(restartStore.phase).toBe('unchanged');
        expect(restartStore.pending).toBe(false);
    });

    it('notices a restart right after the answer that told about it', async () => {
        const board = new Board(100);
        board.latency = 1900;
        firmwareStore.seen('v1.0.0', 100);
        await seconds(5);
        // The answer took 10 seconds, so the board is back by now
        const asked = { at: Date.now(), uptime: firmwareStore.uptime };
        board.restartIn(0.1);
        await seconds(10);
        firmwareStore.seen('v1.0.0', 1);
        restartStore.expect(NOTICE, asked);
        expect(await untilBack(30)).toBeLessThanOrEqual(5);
        expect(restartStore.returns).toBe(1);
    });

    it('waits 2 seconds for an answer while the board is away', async () => {
        const waited: number[] = [];
        vi.stubGlobal('fetch', (_url: string, { signal }: RequestInit) => new Promise((_resolve, reject) => {
            const from = Date.now();
            signal!.addEventListener('abort', () => { waited.push(Date.now() - from); reject(signal!.reason); });
        }));
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(9);
        expect(waited).toEqual([2000, 2000]);
    });

    describe('after the answer got lost', () => {
        const failure = { title: "Couldn't join Attic", message: 'Why' };

        it('says so once the board turns out to run on', async () => {
            new Board(100);
            restartStore.expect({ ...NOTICE, failure }, { at: Date.now() });
            await seconds(3);
            expect(restartStore.phase).toBe('restarting');
            await seconds(5);
            expect(restartStore.phase).toBe('unchanged');
            expect(restartStore.pending).toBe(false);
        });

        it('keeps saying so over a missed answer, until it\'s dismissed', async () => {
            const board = new Board(100);
            restartStore.expect({ ...NOTICE, failure }, { at: Date.now() });
            await seconds(8);
            board.away = [Date.now(), Date.now() + 5000];
            for (let i = 0; i < 10; i++) {
                await seconds(1);
                expect(restartStore.phase).toBe('unchanged');
            }
            restartStore.dismiss();
            expect(restartStore.phase).toBe('none');
            board.asked = 0;
            await seconds(10);
            expect(board.asked).toBeLessThanOrEqual(1);
        });

        it('can\'t be dismissed before that', async () => {
            new Board(100);
            restartStore.expect({ ...NOTICE, failure }, { at: Date.now() });
            restartStore.dismiss();
            expect(restartStore.notice).not.toBeNull();
        });

        it('follows a restart like any other', async () => {
            const board = new Board(100);
            restartStore.expect({ ...NOTICE, failure }, { at: Date.now() });
            board.restartIn(2);
            await seconds(9);
            expect(restartStore.phase).toBe('restarting');
            expect(await untilBack(20)).toBeLessThanOrEqual(5);
            expect(restartStore.returns).toBe(1);
        });
    });

    it('waits for the restart that was asked for last', async () => {
        const board = new Board(100);
        restartStore.expect(NOTICE, { at: Date.now() });
        board.restartIn(2);
        await seconds(9.9);
        // Up again, but it hasn't been asked since. Another restart now is one after this start
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(8);
        expect(restartStore.notice).not.toBeNull();
        expect(restartStore.returns).toBe(0);
        board.restartIn(0);
        await untilBack();
        expect(restartStore.returns).toBe(1);
    });

    it('asks in a single loop, however often a restart is asked for', async () => {
        const board = new Board(100);
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(5);
        restartStore.expect(NOTICE, { at: Date.now() });
        restartStore.expect(NOTICE, { at: Date.now() });
        board.asked = 0;
        await seconds(21);
        expect(board.asked).toBeLessThanOrEqual(10);

        // And none once it's back
        board.restartIn(0);
        await untilBack();
        board.asked = 0;
        await seconds(60);
        expect(board.asked).toBe(0);
    });

    it('takes a new version as proof of the restart, and reloads the page', async () => {
        const board = new Board(100);
        board.usesUptime = false;
        restartStore.expect(NOTICE, { at: Date.now() });
        board.version = 'v1.1.0';
        await seconds(3);
        expect(reload).toHaveBeenCalledOnce();
        // Keeps the notice up meanwhile
        expect(restartStore.notice).not.toBeNull();
    });

    it('is done after a new version if edits keep the page from reloading', async () => {
        trackEdits(() => true);
        const board = new Board(100);
        // So only the version tells, and it wasn't seen to be away
        board.usesUptime = false;
        restartStore.expect(NOTICE, { at: Date.now() });
        await seconds(3);
        expect(restartStore.notice).not.toBeNull();
        board.version = 'v1.1.0';
        expect(await untilBack()).toBeLessThanOrEqual(3);
        expect(restartStore.returns).toBe(1);
        expect(firmwareStore.changed).toBe(true);
        expect(reload).not.toHaveBeenCalled();
    });
});

describe('FirmwareStore', () => {
    it('reloads the page once when the board runs other firmware', () => {
        firmwareStore.seen('v1.0.0');
        expect(reload).not.toHaveBeenCalled();
        firmwareStore.seen('v1.1.0');
        firmwareStore.seen('v1.1.0');
        expect(reload).toHaveBeenCalledOnce();
    });

    it('leaves the reload to the user while a form has unsaved edits', () => {
        let edited = true;
        const clean = trackEdits(() => false);
        const stop = trackEdits(() => edited);
        firmwareStore.seen('v1.1.0');
        expect(firmwareStore.changed).toBe(true);
        expect(reload).not.toHaveBeenCalled();

        // Until they're gone
        edited = false;
        firmwareStore.seen('v1.1.0');
        expect(reload).toHaveBeenCalledOnce();
        clean();
        stop();
    });

    it('reloads once when the user asks for it', () => {
        const stop = trackEdits(() => true);
        firmwareStore.seen('v1.1.0');
        firmwareStore.reload();
        firmwareStore.reload();
        expect(reload).toHaveBeenCalledOnce();
        stop();
    });

    it('forgets about other firmware once the board went back to this one', () => {
        const stop = trackEdits(() => true);
        firmwareStore.seen('v1.1.0');
        firmwareStore.seen('v1.0.0');
        expect(firmwareStore.changed).toBe(false);
        stop();
        firmwareStore.seen('v1.0.0');
        expect(reload).not.toHaveBeenCalled();
    });
});
