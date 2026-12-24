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
            .mockResolvedValueOnce(new Response('{"firmwareVersion":"v1.1.0"}'));
        vi.stubGlobal('fetch', fetch);
        const version = restart.waitForBoard();
        await vi.runAllTimersAsync();
        expect(await version).toBe('v1.1.0');
        expect(fetch).toHaveBeenCalledTimes(3);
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
