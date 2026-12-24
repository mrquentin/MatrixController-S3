import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';
import {decodeFrame, watchPanel} from '../src/lib/mirror';

function frame(width: number, height: number, length = width * height * 3) {
    const data = new Uint8Array(4 + length).map((_, i) => i);
    new DataView(data.buffer).setUint16(0, width, true);
    new DataView(data.buffer).setUint16(2, height, true);
    return data.buffer;
}

describe('decodeFrame', () => {
    it('reads the size and the pixels', () => {
        const {width, height, rgb} = decodeFrame(frame(2, 1));
        expect([width, height]).toEqual([2, 1]);
        expect([...rgb]).toEqual([4, 5, 6, 7, 8, 9]);
        expect(decodeFrame(frame(300, 1)).width).toBe(300);
    });

    it.each([
        ['empty', new ArrayBuffer(0)],
        ['cut in the header', new ArrayBuffer(3)],
        ['no pixels', frame(0, 0)],
        ['cut short', frame(128, 64, 128 * 64 * 3 - 1)],
        ['too long', frame(128, 64, 128 * 64 * 3 + 1)],
        ['a web page', new TextEncoder().encode('<!doctype html><html></html>').buffer],
    ])('refuses an answer that is %s', (_, data) => {
        expect(() => decodeFrame(data)).toThrow("isn't a picture");
    });
});

describe('watchPanel', () => {
    const fetch = vi.fn();
    const onFrame = vi.fn();
    const onLate = vi.fn();

    // Never answers, but gives up when told to, like the real one
    const hang = (_: string, {signal}: RequestInit) =>
        new Promise((_, reject) => signal!.addEventListener('abort', () => reject(signal!.reason)));

    beforeEach(() => {
        vi.useFakeTimers();
        vi.resetAllMocks();
        vi.stubGlobal('fetch', fetch);
        fetch.mockImplementation(async () => new Response(frame(2, 1)));
    });
    afterEach(() => {
        vi.useRealTimers();
        vi.unstubAllGlobals();
    });

    it('asks a few times a second until stopped', async () => {
        const stop = watchPanel(onFrame, onLate);
        await vi.advanceTimersByTimeAsync(1000);
        expect(fetch).toHaveBeenCalledWith('/api/system/panel', expect.anything());
        expect(onFrame.mock.calls.length).toBeGreaterThanOrEqual(5);
        expect(onFrame.mock.calls.length).toBeLessThanOrEqual(8);
        expect(onLate).not.toHaveBeenCalled();

        stop();
        fetch.mockClear();
        await vi.advanceTimersByTimeAsync(10_000);
        expect(fetch).not.toHaveBeenCalled();
    });

    it('waits for each answer before asking again', async () => {
        fetch.mockImplementation(hang);
        const stop = watchPanel(onFrame, onLate);
        await vi.advanceTimersByTimeAsync(4000);
        expect(fetch).toHaveBeenCalledTimes(1);
        stop();
    });

    it('mentions nothing about a lost answer or two', async () => {
        fetch.mockResolvedValueOnce(new Response('{"result":"error","details":"No new picture yet"}', {status: 503}));
        fetch.mockRejectedValueOnce(new TypeError('Failed to fetch'));
        const stop = watchPanel(onFrame, onLate);
        await vi.advanceTimersByTimeAsync(10_000);
        expect(onFrame).toHaveBeenCalled();
        expect(onLate).not.toHaveBeenCalled();
        stop();
    });

    it.each([
        ['is refused', async () => new Response('{"result":"error","details":"Too many people are watching"}', {status: 503}), 'Too many people are watching'],
        ['is unreachable', async () => { throw new TypeError('Failed to fetch') }, "The controller doesn't answer"],
        ['gets something else', async () => new Response('oops'), "The controller's answer isn't a picture of the panel"],
    ])('says why there is no picture when it %s', async (_, answer, reason) => {
        fetch.mockImplementation(answer);
        const stop = watchPanel(onFrame, onLate);
        await vi.advanceTimersByTimeAsync(1999);
        expect(onLate).not.toHaveBeenCalled();
        await vi.advanceTimersByTimeAsync(1);
        expect(onLate).toHaveBeenLastCalledWith(reason);
        stop();
    });

    it('notices within 2 seconds that the board is gone, and recovers', async () => {
        const stop = watchPanel(onFrame, onLate);
        await vi.advanceTimersByTimeAsync(0);
        expect(onFrame).toHaveBeenCalledTimes(1);
        fetch.mockImplementationOnce(hang);
        await vi.advanceTimersByTimeAsync(2000);
        // Not known yet why: this answer may still come
        expect(onLate.mock.calls).toEqual([['']]);
        await vi.advanceTimersByTimeAsync(3150);
        expect(onLate).toHaveBeenLastCalledWith("The controller doesn't answer");
        await vi.advanceTimersByTimeAsync(500);
        expect(onFrame).toHaveBeenCalledTimes(2);
        onLate.mockClear();
        await vi.advanceTimersByTimeAsync(5000);
        expect(onLate).not.toHaveBeenCalled();
        stop();
    });

    it('stays silent once stopped, even with an answer on its way', async () => {
        fetch.mockImplementation(hang);
        const stop = watchPanel(onFrame, onLate);
        stop();
        await vi.advanceTimersByTimeAsync(10_000);
        expect(fetch).toHaveBeenCalledTimes(1);
        expect(onFrame).not.toHaveBeenCalled();
        expect(onLate).not.toHaveBeenCalled();
    });
});
