import {afterEach, describe, expect, it, vi} from 'vitest';
import {apiRequest, errorDetails} from '../src/lib/api';

function respond(status: number, body: unknown) {
    const text = typeof body === 'string' ? body : JSON.stringify(body);
    return vi.fn().mockResolvedValue(new Response(text, { status }));
}

afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
});

describe('errorDetails', () => {
    it('uses the details of a board error', () => {
        expect(errorDetails('{"result":"error","details":"Wrong update password"}', 401)).toBe('Wrong update password');
    });

    it('falls back to the status for anything else', () => {
        expect(errorDetails('Not found', 404)).toBe('Server Error: 404');
        expect(errorDetails('{"result":"error"}', 500)).toBe('Server Error: 500');
        expect(errorDetails('', 503)).toBe('Server Error: 503');
    });
});

describe('apiRequest', () => {
    it('returns the parsed answer', async () => {
        vi.stubGlobal('fetch', respond(200, { ssid: 'Home' }));
        expect(await apiRequest<{ ssid: string }>('/api/system/wifi')).toEqual({
            data: { ssid: 'Home' }, error: null
        });
    });

    it('sends JSON bodies and extra headers', async () => {
        const fetch = respond(200, { result: 'success' });
        vi.stubGlobal('fetch', fetch);
        await apiRequest('/api/system/update/verify', 'POST', { a: 1 }, { 'X-Update-Password': 'secret' });

        const [url, options] = fetch.mock.calls[0];
        expect(url).toBe('/api/system/update/verify');
        expect(options.method).toBe('POST');
        expect(options.body).toBe('{"a":1}');
        expect(options.cache).toBe('no-store');
        expect(options.headers).toMatchObject({ 'Content-Type': 'application/json', 'X-Update-Password': 'secret' });
    });

    it('reports the board\'s error details', async () => {
        vi.stubGlobal('fetch', respond(429, { result: 'error', details: 'Too many wrong passwords' }));
        expect(await apiRequest('/api/system/update/verify', 'POST')).toEqual({
            data: null, error: 'Too many wrong passwords', status: 429
        });
    });

    it('takes a change as made when only its answer can\'t be read', async () => {
        vi.stubGlobal('fetch', respond(200, '<html>'));
        expect(await apiRequest('/api/apps/active', 'POST')).toEqual({ data: null, error: null });
        // There's nothing to show without the data though
        expect(await apiRequest('/api/apps')).toMatchObject({ data: null, error: expect.any(String), status: 200 });

        // Cut off while reading a refusal
        vi.stubGlobal('fetch', vi.fn().mockResolvedValue({
            ok: false, status: 503, text: () => Promise.reject(new TypeError('Load failed'))
        }));
        expect(await apiRequest('/api/apps/active', 'POST')).toEqual({ data: null, error: 'Load failed', status: 503 });
    });

    it('reports network failures', async () => {
        vi.stubGlobal('fetch', vi.fn().mockRejectedValue(new TypeError('Failed to fetch')));
        const response = await apiRequest('/api/system/status');
        expect(response.error).toBe('Failed to fetch');
        expect(response.status).toBeUndefined();
    });

    it('gives up on a board that never answers', async () => {
        vi.useFakeTimers();
        vi.stubGlobal('fetch', vi.fn((_url: string, options: RequestInit) => new Promise((_resolve, reject) => {
            options.signal!.addEventListener('abort', () => reject(options.signal!.reason));
        })));
        let response: unknown = null;
        apiRequest('/api/system/status').then(r => response = r);
        await vi.advanceTimersByTimeAsync(9900);
        expect(response).toBeNull();
        await vi.advanceTimersByTimeAsync(200);
        expect(response).toEqual({ data: null, error: "The controller didn't answer within 10 seconds" });
    });

    it('leaves no timer behind', async () => {
        vi.useFakeTimers();
        vi.stubGlobal('fetch', respond(200, {}));
        await apiRequest('/api/system/status');
        expect(vi.getTimerCount()).toBe(0);
    });
});
