import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';

let restart: typeof import('../src/lib/restart');

beforeEach(async () => {
    vi.useFakeTimers();
    // Forgets the version of the previous test
    vi.resetModules();
    restart = await import('../src/lib/restart');
});

afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
});

describe('waitForBoard', () => {
    it('keeps asking until the board is up again', async () => {
        const fetch = vi.fn()
            .mockRejectedValueOnce(new TypeError('Failed to fetch'))
            .mockResolvedValueOnce(new Response('', { status: 503 }))
            .mockResolvedValueOnce(new Response('{"firmwareVersion":"v1.1.0","uptimeSeconds":9}'));
        vi.stubGlobal('fetch', fetch);
        const version = restart.waitForBoard();
        await vi.runAllTimersAsync();
        expect(await version).toBe('v1.1.0');
        expect(fetch).toHaveBeenCalledTimes(3);
    });

    // A board up for uptime seconds that restarts after some seconds, and answers again 8 seconds later
    function restartingAfter(seconds: number, uptime: number) {
        const asked = Date.now();
        vi.stubGlobal('fetch', vi.fn(async () => {
            const elapsed = (Date.now() - asked) / 1000;
            if (elapsed > seconds && elapsed < seconds + 8) throw new TypeError('Failed to fetch');
            const up = elapsed <= seconds ? uptime + elapsed : elapsed - seconds;
            return new Response(JSON.stringify({ firmwareVersion: 'v1.0.0', uptimeSeconds: Math.floor(up) }));
        }));
        return asked;
    }

    it.each([
        { name: 'at once', seconds: 2, uptime: 86400 },
        { name: 'at once, soon after its last start', seconds: 2, uptime: 10 },
        // While fresh firmware is on probation
        { name: 'held for 25 seconds', seconds: 25, uptime: 5 },
    ])('waits for a restart $name', async ({ seconds, uptime }) => {
        const asked = restartingAfter(seconds, uptime);
        const { startedAt } = (await restart.askBoard())!;
        await vi.advanceTimersByTimeAsync(5000);

        let backAfter = 0;
        const version = restart.waitForBoard(startedAt).then(v => { backAfter = (Date.now() - asked) / 1000; return v; });
        await vi.runAllTimersAsync();
        expect(await version).toBe('v1.0.0');
        expect(backAfter).toBeGreaterThanOrEqual(seconds + 8);
        expect(backAfter).toBeLessThanOrEqual(seconds + 10);
    });

    it('gives up on a board that answers but never restarts', async () => {
        restartingAfter(Infinity, 100);
        const { startedAt } = (await restart.askBoard())!;
        const version = restart.waitForBoard(startedAt);
        await vi.runAllTimersAsync();
        expect(await version).toBeNull();
    });

    it('takes any answer when looking again', async () => {
        restartingAfter(Infinity, 100);
        expect(await restart.waitForBoard()).toBe('v1.0.0');
    });

    it('gives up on a board that doesn\'t come back', async () => {
        vi.stubGlobal('fetch', vi.fn().mockRejectedValue(new TypeError('Failed to fetch')));
        const version = restart.waitForBoard();
        await vi.runAllTimersAsync();
        expect(await version).toBeNull();
    });
});

describe('checkVersion', () => {
    it('reloads the page only once the board runs other firmware', () => {
        const reload = vi.fn();
        vi.stubGlobal('location', { reload });
        expect(restart.checkVersion('v1.0.0')).toBe(false);
        expect(restart.checkVersion('v1.0.0')).toBe(false);
        expect(reload).not.toHaveBeenCalled();
        expect(restart.checkVersion('v1.1.0')).toBe(true);
        expect(reload).toHaveBeenCalledOnce();
    });
});
