import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';
import type {AppInfo, Catalog} from '../src/lib/interfaces';
import {describePermissions} from '../src/lib/permissions';

const CATALOG = '/api/apps/catalog', INSTALL = '/api/apps/catalog/install';
let catalog: Catalog;
let answers: Record<string, { status: number, body: unknown }>;
let installed: AppInfo[];
let sent: { url: string, body: any, password: string | undefined }[];
let store: typeof import('../src/lib/services/catalog.svelte')['catalogStore'];
let isNewer: typeof import('../src/lib/services/catalog.svelte')['isNewer'];

const app = (version: string, source = 'a/b'): AppInfo => ({
    id: 'demo', name: 'Demo', schema: [], config: {},
    package: { version, source, description: '', icon: '', tint: '', permissions: { hosts: [], lan: '' } },
});

beforeEach(async () => {
    catalog = { busy: false, repositories: [{ name: 'a/b', official: true, checkedSecondsAgo: 1, apps: [
        { id: 'demo', name: 'Demo', description: '', icon: '', tint: '', version: '1.10.0', sha256: 'abc' }] }] };
    installed = [];
    answers = {};
    sent = [];
    vi.useFakeTimers();
    vi.stubGlobal('fetch', async (url: string, options: RequestInit) => {
        if (options.method === 'POST') sent.push({ url, body: options.body && JSON.parse(String(options.body)), password: (options.headers as Record<string, string>)['X-Update-Password'] });
        const { status, body } = answers[url] ?? { status: 200, body: url === CATALOG ? catalog : url === '/api/apps' ? { active: null, rotation: { enabled: false, apps: [] }, apps: installed } : {} };
        return new Response(JSON.stringify(body), { status });
    });
    vi.resetModules();
    ({ catalogStore: store, isNewer } = await import('../src/lib/services/catalog.svelte'));
});
afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
});

describe('updates', () => {
    it('compares versions by number', () => {
        expect(isNewer('1.10.0', '1.9.9')).toBe(true);
        expect(isNewer('1.9.9', '1.10.0')).toBe(false);
        expect(isNewer('1.0.0', '1.0.0')).toBe(false);
        expect(isNewer('2.0.0', '1.99.99')).toBe(true);
    });

    it('come only from where the app is from', async () => {
        await store.load();
        expect(store.updateFor(app('1.9.0'))?.version).toBe('1.10.0');
        expect(store.updateFor(app('1.10.0'))).toBeUndefined();
        expect(store.updateFor(app('1.9.0', 'c/d'))).toBeUndefined();
        expect(store.updateFor(app('1.9.0', ''))).toBeUndefined();
    });
});

describe('installing', () => {
    it('waits for the board to be done, and tells why it failed', async () => {
        await store.load();
        store.password = 'secret';
        catalog = { ...catalog, busy: true, installing: 'demo' };
        const result = store.install('a/b', catalog.repositories[0].apps[0]);
        await vi.advanceTimersByTimeAsync(2500);
        catalog = { ...catalog, busy: false, installing: undefined, error: 'Not enough storage' };
        await vi.advanceTimersByTimeAsync(1500);
        expect(await result).toBe('Not enough storage');
        expect(sent).toEqual([{ url: INSTALL, body: { repository: 'a/b', id: 'demo', version: '1.10.0', sha256: 'abc' }, password: 'secret' }]);
    });

    it('only counts once the app is there', async () => {
        await store.load();
        // The controller restarted during the download, and has forgotten about it
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toMatch("wasn't installed");
        installed = [app('1.10.0')];
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toBeNull();
    });

    it('asks for the password again after a wrong one, but not after other failures', async () => {
        await store.load();
        installed = [app('1.10.0')];
        store.tryPassword('right');
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toBeNull();
        expect(store.password).toBe('right');
        // Not the one that nobody checked, as there was none to check it against
        store.password = '';
        answers[INSTALL] = { status: 409, body: { details: 'Set an update password first' } };
        store.tryPassword('anything');
        await store.install('a/b', catalog.repositories[0].apps[0]);
        expect(store.password).toBe('');
        store.password = 'right';
        answers[INSTALL] = { status: 409, body: { details: 'Busy' } };
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toBe('Busy');
        expect(store.password).toBe('right');
        // A right one isn't asked for again because something else was wrong
        store.password = '';
        store.tryPassword('right');
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toBe('Busy');
        expect(store.password).toBe('right');
        answers[INSTALL] = { status: 401, body: { details: 'Wrong update password' } };
        expect(await store.install('a/b', catalog.repositories[0].apps[0])).toBe('Wrong update password');
        expect(store.password).toBe('');
    });
});

it('says what an app may reach', () => {
    expect(describePermissions({ hosts: ['a.example'], lan: '' })).toEqual(['Connects to a.example']);
    expect(describePermissions({ hosts: [], lan: 'host' })[0]).toMatch('on your network');
    expect(describePermissions(undefined)).toEqual(["Doesn't use the network"]);
});
