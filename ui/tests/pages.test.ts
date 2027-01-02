// @vitest-environment happy-dom
import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';
import type {BoardReset, UpdateStatus} from '../src/lib/interfaces';

const UNSAVED = "Applied, but couldn't be saved: it's lost at the next restart";
const APPS = '/api/apps', CONFIG = '/api/system/config', STATUS = '/api/system/status', WIFI = '/api/system/wifi', UPDATE = '/api/system/update', LOG = '/api/system/log', STATUS_RESETS = '/api/system/resets';

// What the board answers and when: each entry is for one request, further ones are answered normally at once
interface Answer { after?: number, status?: number, lost?: boolean }
let answers: Record<string, Answer[]>;
let board: ReturnType<typeof createBoard>;
let sent: { request: string, body: any }[];
let uploads: { finish: () => void }[];
let passwords: string[];
let reload: ReturnType<typeof vi.fn>;
let removed: string[];
let restartStore: typeof import('../src/lib/services/restart.svelte')['restartStore'];
let close: () => void;
let browser: ReturnType<typeof createHistory>;

function createBoard() {
    return {
        version: 'v1.0.0',
        bootedAt: Date.now() - 100_000,
        active: 'clock',
        rotation: { enabled: false, apps: [] as { id: string, seconds: number }[] },
        text: { text: 'Hello', color: '#FF8800' },
        brightness: 40,
        network: 'Home',
        update: {} as Partial<UpdateStatus>,
        boot: 1,
        log: '  0.001 Booted\n',
        resets: [{ reason: 'POWER_ON', fault: false }] as BoardReset[],
    };
}

// The browser's history. Like in a real one, going back takes a moment
function createHistory() {
    const entries: unknown[] = [null];
    let at = 0;
    return {
        get state() { return entries[at]; },
        get depth() { return at; },
        replaceState(state: unknown) { entries[at] = structuredClone(state); },
        pushState(state: unknown) { entries.splice(++at, Infinity, structuredClone(state)); },
        go(steps: number) {
            setTimeout(() => {
                if (!entries[at + steps]) throw new Error('Left the page');
                at += steps;
                onPopState(new PopStateEvent('popstate', { state: entries[at] as object }));
            }, 5);
        },
    };
}
let onPopState: (event: PopStateEvent) => void;
let listening: { mockRestore: () => void };

function read(path: string): unknown {
    switch (path) {
        case APPS: return {
            active: board.active,
            rotation: structuredClone(board.rotation),
            apps: [
                { id: 'clock', name: 'Clock', schema: [], config: {} },
                { id: 'text', name: 'Text', config: { ...board.text }, schema: [
                    { key: 'text', label: 'Text', type: 'text', maxLength: 32 },
                    { key: 'color', label: 'Color', type: 'color' },
                ] },
                { id: 'weather', name: 'Weather', schema: [], config: {} },
            ].filter(({ id }) => !removed.includes(id)),
        };
        case APPS + '/active': return { active: board.active, rotating: board.rotation.enabled };
        case APPS + '/rotation': return structuredClone(board.rotation);
        case CONFIG: return {
            config: { debug: false, timezone: 'UTC0', display: { brightness: board.brightness, doubleBuffer: false, orientation: 'auto' } },
            limits: { panelWidth: 128, panelHeight: 64, maxBrightness: 200 },
        };
        case STATUS: return {
            firmwareVersion: board.version, uptimeSeconds: Math.floor((Date.now() - board.bootedAt) / 1000), resetReason: 'SOFTWARE', wifiMDNSName: 'matrix', psramSize: 1, psramFree: 1, storage: 'ok',
        };
        case STATUS_RESETS: return { resets: structuredClone(board.resets) };
        case WIFI: return { ssid: board.network, hostname: 'matrix.local' };
        case WIFI + '/scan': return [];
        case UPDATE: return {
            version: board.version, slot: 'ota_0', state: 'idle', source: null, written: 0, size: 0, maxSize: 3_000_000, passwordSet: true,
            passwordMinLength: 8, passwordMaxLength: 64, networkUpload: { listening: false, port: 3232, restartNeeded: false },
            release: { repo: 'a/b', checkIntervalHours: 24, busy: false, job: 'check', checkedSecondsAgo: 60 }, ...board.update,
        };
        default: return { result: 'success' };
    }
}

async function answer(path: string, options: RequestInit): Promise<Response> {
    // The live picture, asked for all the time
    if (path === '/api/system/panel') return new Response('{}', { status: 503 });
    if (path.startsWith(LOG + '?after=')) {
        const after = Number(path.split('=')[1]), from = after > board.log.length ? 0 : after;
        return new Response(JSON.stringify({ boot: board.boot, from, end: board.log.length, text: board.log.slice(from) }));
    }
    const request = `${options.method} ${path}`;
    const body = options.body && JSON.parse(String(options.body));
    sent.push({ request, body });
    const { after = 0, status = 200, lost = false } = answers[request]?.shift() ?? {};
    if (options.method === 'POST' && (status === 200 || status === 500)) {
        if (path === '/api/apps/active') {
            board.active = body.id;
            board.rotation.enabled = false;
        }
        if (path === '/api/apps/rotation') {
            Object.assign(board.rotation, body);
            board.rotation.enabled &&= board.rotation.apps.length > 1;
        }
        if (path === '/api/apps/config') board.text = body.config;
        if (path === CONFIG) board.brightness = body.display.brightness;
    }
    // As the board was when it was asked
    const data = path === '/api/apps/config' ? { config: body.config } : read(path);
    await new Promise<void>((resolve, reject) => {
        setTimeout(() => lost ? reject(new TypeError('Failed to fetch')) : resolve(), after);
        options.signal!.addEventListener('abort', () => reject(options.signal!.reason));
    });
    return new Response(JSON.stringify(status === 200 ? data : { details: status === 500 ? UNSAVED : `Error ${status}` }), { status });
}

const pass = (ms = 50) => vi.advanceTimersByTimeAsync(ms);
const showing = (name: string) => expect(find('main section h2').textContent).toBe(name);
const page = () => document.querySelector('main')!.textContent!.replace(/\s+/g, ' ');
const alerts = () => [...document.querySelectorAll('main [role=alert]')].map(alert => alert.textContent!.trim());

function find<T extends HTMLElement>(selector: string, text = ''): T {
    const found = [...document.querySelectorAll<T>(selector)].find(element => element.textContent!.includes(text));
    if (!found) throw new Error(`No ${selector} with "${text}" in: ${page()}`);
    return found;
}

async function click(text: string, selector = 'main button') {
    find(selector, text).click();
    await pass();
}

async function type(selector: string, value: string) {
    const input = find<HTMLInputElement>(selector);
    input.value = value;
    input.dispatchEvent(new Event('input', { bubbles: true }));
    await pass(0);
}

const value = (selector: string) => find<HTMLInputElement>(selector).value;
const tab = (name: string) => click(name, 'nav button');
const confirm = (label: string) => click(label, 'dialog[open] button');
const TEXT = 'main input[type=text]';
const NETWORK = 'input[placeholder^="Pick one"]';

async function openText() {
    await click('', 'main [aria-label="Text settings"]');
}

async function openWifi(network: string) {
    await click('Change network');
    await type(NETWORK, network);
}

async function join() {
    await click('Join network');
    await confirm('Restart');
}

// The board is back from a restart
async function restarted() {
    restartStore.returns++;
    await pass();
}

beforeEach(async () => {
    vi.useFakeTimers();
    vi.resetModules();
    answers = {};
    board = createBoard();
    sent = [];
    uploads = [];
    passwords = [];
    removed = [];
    reload = vi.fn();
    vi.stubGlobal('fetch', answer);
    vi.stubGlobal('location', { reload });
    vi.stubGlobal('scrollTo', () => {});
    browser = createHistory();
    vi.stubGlobal('history', browser);
    // Only the page under test may hear about it, not the ones from earlier tests
    const listen = window.addEventListener.bind(window);
    listening = vi.spyOn(window, 'addEventListener').mockImplementation((type: string, listener: any, options?: any) => {
        if (type === 'popstate') onPopState = listener;
        else listen(type, listener, options);
    });
    vi.stubGlobal('WebSocket', class { constructor() { setTimeout(() => (this as any).onopen(), 0); } });
    vi.stubGlobal('XMLHttpRequest', class {
        upload = {};
        status = 200;
        open() {}
        setRequestHeader(name: string, value: string) { if (name === 'X-Update-Password') passwords.push(value); }
        send() { uploads.push({ finish: () => (this as any).onload() }); }
    });
    // Without animations. The DOM's own ones reject when they're cancelled
    vi.spyOn(Element.prototype, 'animate').mockImplementation(() => ({ cancel() {} }) as Animation);
    vi.stubGlobal('matchMedia', () => ({ matches: true, addEventListener() {}, removeEventListener() {} }));

    const { mount, unmount } = await import('svelte');
    const { default: App } = await import('../src/App.svelte');
    ({ restartStore } = await import('../src/lib/services/restart.svelte'));
    const app = mount(App, { target: document.body });
    close = () => unmount(app);
    await pass();
});

afterEach(() => {
    restartStore.notice = null;
    close();
    listening.mockRestore();
    document.body.innerHTML = '';
    vi.useRealTimers();
    vi.unstubAllGlobals();
});

describe('going back', () => {
    const title = () => find('main h1').textContent;
    const back = async () => { browser.go(-1); await pass(); };

    it('returns to the page before, across tabs', async () => {
        await openText();
        await tab('Settings');
        await click('Firmware');
        expect(title()).toBe('Firmware');
        await back();
        expect(title()).toBe('Settings');
        await back();
        expect(title()).toBe('Text');
        await back();
        expect(title()).toBe('Apps');
        expect(browser.depth).toBe(0);
    });

    it('takes no extra step after the page\'s own back button', async () => {
        await openText();
        await click('Apps');
        expect(title()).toBe('Apps');
        expect(browser.depth).toBe(0);
    });

    it('can be followed by another page at once', async () => {
        await openText();
        find('main button', 'Apps').click();
        await pass(0);
        find('nav button', 'Status').click();
        await pass();
        expect(title()).toBe('Status');
        expect(browser.depth).toBe(1);
        await back();
        expect(title()).toBe('Apps');
    });

    it('closes a dialog and keeps the page', async () => {
        await tab('Settings');
        await openWifi('Other');
        await click('Join network');
        await back();
        expect(document.querySelector('dialog[open]')).toBeNull();
        expect(value(NETWORK)).toBe('Other');
        await click('Join network');
        await confirm('Cancel');
        expect(browser.depth).toBe(2);
        await back();
        expect(title()).toBe('Settings');
    });

    it('leaves a dialog open while its change is under way', async () => {
        board.update = { release: { repo: 'a/b', checkIntervalHours: 24, busy: false, job: 'check', checkedSecondsAgo: 60, latest: 'v1.1.0', updateAvailable: true } as UpdateStatus['release'] };
        await tab('Settings');
        await click('Firmware');
        await click('Install v1.1.0');
        await type('dialog[open] input', 'password1');
        answers['POST /api/system/update/release/install'] = [{ after: 1000, status: 401 }];
        await confirm('Install');
        await back();
        expect(find('dialog[open]').textContent).toContain('Working');
        expect(browser.depth).toBe(3);
        await pass(1000);
        expect(find('dialog[open] [role=alert]').textContent).toBe('Error 401');
        await back();
        expect(document.querySelector('dialog[open]')).toBeNull();
        expect(title()).toBe('Firmware');
    });
});

describe('the rotation', () => {
    const ROTATION = 'POST /api/apps/rotation';
    const two = [{ id: 'clock', seconds: 30 }, { id: 'text', seconds: 60 }];
    const label = (name: string) => find<HTMLButtonElement>(`main [aria-label="${name}"]`);
    const press = async (name: string) => { label(name).click(); await pass(); };
    const open = () => press('Edit the rotation');
    const changes = () => sent.filter(({ request }) => request === ROTATION).map(({ body }) => body);
    async function has(rotation: typeof board.rotation) {
        board.rotation = rotation;
        await restarted();
    }

    it('is set up and started in one go', async () => {
        await open();
        expect(find<HTMLButtonElement>('button', 'Start rotation').disabled).toBe(true);
        await press('Add Clock');
        await press('Add Text');
        await press('Add Weather');
        await press('Move Weather up');
        await press('Remove Clock');
        await click('Start rotation');
        const apps = [{ id: 'weather', seconds: 30 }, { id: 'text', seconds: 30 }];
        expect(changes()).toEqual([{ apps }, { enabled: true }]);
        expect(board.rotation).toEqual({ enabled: true, apps });
        expect(page()).toContain('Stop rotation');
        await click('Apps');
        expect(page()).toContain('Weather, Text');
    });

    it('does not start when the list could not be saved', async () => {
        answers[ROTATION] = [{ status: 400 }];
        await open();
        await press('Add Clock');
        await press('Add Text');
        await click('Start rotation');
        expect(changes()).toHaveLength(1);
        expect(alerts()).toHaveLength(1);
        expect(page()).toContain('Start rotation');
        await click('Apps');
        expect(page()).toContain('Changes not saved');
    });

    it('shows whose turn it is, until it is stopped elsewhere', async () => {
        await has({ enabled: true, apps: two });
        board.active = 'text';
        await pass(2000);
        expect(find('main li', 'Text').textContent).toContain('Showing');
        board.rotation.enabled = false;
        await pass(2000);
        expect(label('Start the rotation')).toBeTruthy();
        const asked = sent.length;
        await pass(10_000);
        expect(sent.length).toBe(asked);
    });

    it('stops when an app is shown', async () => {
        await has({ enabled: true, apps: two });
        await press('Show Weather on the panel');
        expect(board).toMatchObject({ active: 'weather', rotation: { enabled: false } });
        expect(label('Start the rotation')).toBeTruthy();
    });

    it('is not put back by an answer from before a switch', async () => {
        await has({ enabled: true, apps: two });
        answers['GET /api/apps/active'] = [{ after: 500 }];
        await pass(1950);
        await press('Show Weather on the panel');
        await pass(1000);
        expect(find('main li', 'Weather').textContent).toContain('Showing');
        expect(label('Start the rotation')).toBeTruthy();
    });

    it.each([[400, "Couldn't start the rotation", 'Start'], [500, "The change wasn't saved", 'Stop']])('tells why it did not start with %i', async (status, title, next) => {
        await has({ enabled: false, apps: two });
        answers[ROTATION] = [{ status }];
        await press('Start the rotation');
        expect(alerts()[0]).toContain(title);
        expect(label(`${next} the rotation`)).toBeTruthy();
    });
});

describe('leaving a form', () => {
    it('shows what was saved when it\'s opened again meanwhile', async () => {
        answers['POST /api/apps/config'] = [{ after: 1000 }];
        await openText();
        await type(TEXT, 'New');
        await click('Save changes');
        await click('Apps');
        await openText();
        await pass(1000);
        expect(value(TEXT)).toBe('New');
        expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(true);
    });

    it('takes the board\'s new values when it\'s opened again', async () => {
        await openText();
        await click('Apps');
        board.text.text = 'From elsewhere';
        await restarted();
        await openText();
        expect(value(TEXT)).toBe('From elsewhere');
        expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(true);
    });

    it.each([400, 500])('keeps the text and the failure of a save that ends on another tab with %i', async status => {
        answers['POST /api/apps/config'] = [{ after: 1000, status }];
        await openText();
        await type(TEXT, 'New');
        await click('Save changes');
        await tab('Status');
        await pass(1000);
        await tab('Apps');
        expect(find('main li', 'Text').textContent).toContain('Changes not saved');
        await openText();
        expect(value(TEXT)).toBe('New');
        expect(alerts()).toEqual([expect.stringContaining("Settings weren't saved")]);
        expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(false);
    });

    it('keeps edits in Settings, also from a reload into new firmware', async () => {
        await tab('Settings');
        await type('input[type=range]', '100');
        await tab('Status');
        board.version = 'v1.1.0';
        await click('Refresh');
        expect(reload).not.toHaveBeenCalled();
        expect(page()).toContain('The controller has new firmware');
        await tab('Settings');
        expect(value('input[type=range]')).toBe('100');

        await click('Revert');
        await tab('Status');
        expect(reload).toHaveBeenCalledOnce();
    });

    it('doesn\'t take a picked color for an edit when only its case differs', async () => {
        await openText();
        await type('input[type=color]', '#ff8800');
        expect(find('button', 'Revert').ariaHidden ?? find('button', 'Revert').getAttribute('aria-hidden')).toBe('true');
        await type('input[type=color]', '#00ff00');
        await click('Save changes');
        expect(board.text.color).toBe('#00FF00');
    });
});

it('says Saved for two seconds', async () => {
    await openText();
    for (const text of ['One', 'Two']) {
        await type(TEXT, text);
        await click('Save changes');
        await pass(1800);
        expect(page()).toContain('Saved');
    }
    await pass(200);
    expect(page()).not.toContain('Saved');
});

it('doesn\'t save after a restart until the settings are loaded again', async () => {
    await tab('Settings');
    await type('input[type=range]', '100');
    answers[`GET ${CONFIG}`] = [{ status: 503 }];
    await restarted();
    expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(true);
    await click('Try again');
    expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(false);
    expect(value('input[type=range]')).toBe('100');
});

it('can save on an app\'s page after a restart, however little time passes between the two', async () => {
    await openText();
    // The fake clock otherwise stands still while the pages react
    const time = vi.spyOn(Date, 'now');
    let now = Date.now();
    time.mockImplementation(() => ++now);
    board.text.text = 'From before';
    await restarted();
    time.mockRestore();
    expect(value(TEXT)).toBe('From before');
    await type(TEXT, 'New');
    expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(false);
});

it('shows what was saved when a newer load of the settings failed', async () => {
    await tab('Settings');
    await type('input[type=range]', '100');
    // The save reads the settings again, and the restart overtakes that
    answers[`GET ${CONFIG}`] = [{ after: 1000, status: 503 }, { status: 503 }];
    find('button', 'Save changes').click();
    await pass();
    await restarted();
    await pass(1000);
    expect(value('input[type=range]')).toBe('100');
    expect(document.querySelector('.slider')).not.toBeNull();
    await click('Try again');
    expect(value('input[type=range]')).toBe('100');
});

it('lets go of edits in an app that\'s gone', async () => {
    await openText();
    await type(TEXT, 'New');
    removed = ['text'];
    await restarted();
    expect(page()).toContain('Library');
    board.version = 'v1.1.0';
    await tab('Status');
    expect(reload).toHaveBeenCalled();
});

it('doesn\'t say Saved beside a failure', async () => {
    await openText();
    await type(TEXT, 'One');
    await click('Save changes');
    expect(page()).toContain('Saved');
    answers['POST /api/apps/config'] = [{ status: 500 }];
    await type(TEXT, 'Two');
    await click('Save changes');
    expect(page()).toContain(UNSAVED);
    expect(page()).not.toContain('Saved');
});

it('says in the list that a restart lost a change', async () => {
    answers['POST /api/apps/config'] = [{ status: 500 }];
    await openText();
    await type(TEXT, 'New');
    await click('Save changes');
    await click('Apps');
    expect(find('main li', 'Text').textContent).toContain('Changes not saved');
    board.text.text = 'Hello';
    await restarted();
    expect(find('main li', 'Text').textContent).toContain('Last change was lost');
});

it('says once that a restart lost a change', async () => {
    answers['POST /api/apps/config'] = [{ status: 500 }];
    await openText();
    await type(TEXT, 'New');
    await click('Save changes');
    board.text.text = 'Hello';
    await restarted();
    expect(value(TEXT)).toBe('Hello');
    expect(alerts()).toEqual([expect.stringContaining('Your last change was lost')]);
    expect(find<HTMLButtonElement>('button', 'Save').disabled).toBe(true);
    await click('Apps');
    await openText();
    expect(alerts()).toEqual([]);
});

describe('answers that arrive late', () => {
    it.each([
        { request: APPS, name: 'Apps', change: () => { board.active = 'text'; }, shows: 'Apps Text' },
        { request: CONFIG, name: 'Settings', change: () => { board.brightness = 100; }, shows: '50%' },
        { request: WIFI, name: 'Settings', change: () => { board.network = 'Attic'; }, shows: 'Attic' },
        { request: UPDATE, name: 'Settings', change: () => { board.version = 'v1.1.0'; }, shows: 'v1.1.0' },
        { request: STATUS, name: 'Status', change: () => { board.bootedAt = Date.now() - 5000; }, shows: '00:00:0' },
    ])('don\'t bring back old errors or data: $request', async ({ request, name, change, shows }) => {
        await tab(name);
        for (const status of [200, 503]) {
            // Asked before a restart, answered after it
            answers[`GET ${request}`] = [{ after: 3000, status }];
            await restarted();
            change();
            await restarted();
            expect(page()).toContain(shows);
            await pass(3000);
            expect(page()).toContain(shows);
            expect(alerts()).toEqual([]);
        }
    });

    it('don\'t bring back the old firmware\'s version', async () => {
        await openText();
        await type(TEXT, 'Edited');
        answers[`GET ${STATUS}`] = [{ after: 3000 }];
        await restarted();
        board.version = 'v1.1.0';
        await restarted();
        await pass(3000);
        expect(page()).toContain('The controller has new firmware');
    });

    it('don\'t hold up the ones after them', async () => {
        await tab('Settings');
        await click('Firmware');
        board.update = { state: 'running', size: 100, written: 30 };
        // Every answer takes longer than the time to the next question
        answers[`GET ${UPDATE}`] = Array.from({ length: 20 }, () => ({ after: 2500 }));
        await pass(9100);
        expect(page()).toContain('30%');
    });

    it.each([
        { request: APPS, name: 'Apps', change: () => { board.text.text = 'Newer'; }, shows: async () => { await openText(); return value(TEXT); }, expected: 'Newer' },
        { request: UPDATE, name: 'Settings', change: () => { board.version = 'v1.1.0'; }, shows: async () => page(), expected: 'v1.1.0' },
    ])('to a page that was closed don\'t undo newer ones: $request', async ({ request, name, change, shows, expected }) => {
        answers[`GET ${request}`] = [{ after: 3000 }];
        await tab('Status');
        await tab(name);
        await tab('Status');
        change();
        await tab(name);
        await pass(3000);
        expect(await shows()).toContain(expected);
    });

    it('from before a save don\'t undo it', async () => {
        answers['POST /api/apps/config'] = [{ after: 1000 }];
        await openText();
        await type(TEXT, 'New');
        await click('Save changes');
        // Overtakes the save on its way there, and is back after it
        board.text = { ...board.text, text: 'Hello' };
        answers[`GET ${APPS}`] = [{ after: 2000 }];
        await restarted();
        await pass(2000);
        expect(value(TEXT)).toBe('New');
    });

    it('from after a save do count', async () => {
        await tab('Settings');
        await type('input[type=range]', '100');
        await click('Save changes');
        board.brightness = 20;
        await pass(1000);
        await restarted();
        expect(value('input[type=range]')).toBe('20');
    });
});

it('reads the settings again when they\'re opened', async () => {
    await tab('Settings');
    await tab('Status');
    board.brightness = 100;
    await tab('Settings');
    expect(value('input[type=range]')).toBe('100');
});

it('keeps the accent color for the next visit, and ignores one it doesn\'t have', async () => {
    const { themeStore } = await import('../src/lib/services/theme.svelte');
    const hue = () => document.documentElement.style.getPropertyValue('--hue');
    await tab('Settings');
    find<HTMLInputElement>('input[aria-label=Blue]').click();
    await pass();
    expect(hue()).toBe('255');
    themeStore.hue = 0;
    themeStore.init();
    expect([themeStore.hue, hue()]).toEqual([255, '255']);
    localStorage.setItem('accent', '12');
    themeStore.hue = 40;
    themeStore.init();
    expect(hue()).toBe('40');
    localStorage.clear();
});

it('opens the settings of the app on the panel from its tile, without showing it again', async () => {
    find('[aria-label="Clock, on the panel"]').click();
    await pass();
    expect(page()).toContain('This app has no settings');
    expect(sent.some(({ request }) => request.startsWith('POST'))).toBe(false);
});

describe('Status', () => {
    it('keeps the values when a refresh fails, without counting on', async () => {
        await tab('Status');
        await pass(3000);
        expect(page()).toContain('00:01:43');
        answers[`GET ${STATUS}`] = [{ status: 503 }];
        await click('Refresh');
        expect(alerts()).toEqual([expect.stringMatching(/Couldn't load the status.*Error 503.*Try again/s)]);
        await pass(5000);
        expect(page()).toContain('00:01:43');
        await click('Try again');
        expect(alerts()).toEqual([]);
        expect(page()).toContain('00:01:48');
    });

    it('doesn\'t count the uptime on while the board restarts', async () => {
        await tab('Settings');
        await click('Restart controller');
        await confirm('Restart');
        await tab('Status');
        await pass(1500);
        const before = page().match(/Uptime(\S+)/)![1];
        await pass(1500);
        expect(page()).toContain(`Uptime${before}`);
    });
});

describe('switching apps', () => {
    const show = (name: string) => { find(`button[aria-label="Show ${name} on the panel"]`).click(); };
    const switches = () => sent.filter(({ request }) => request === 'POST /api/apps/active').map(({ body }) => body.id);

    it('ends with the last one on the page and the panel', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000 }];
        show('Text');
        await pass();
        show('Weather');
        await pass();
        expect(switches()).toEqual(['text']);
        await pass(1000);
        expect(switches()).toEqual(['text', 'weather']);
        showing('Weather');
        expect(board.active).toBe('weather');
    });

    it('keeps the order when the page is opened again meanwhile', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000 }];
        show('Text');
        await tab('Status');
        await tab('Apps');
        show('Weather');
        await pass();
        expect(switches()).toEqual(['text']);
        await pass(1000);
        expect(switches()).toEqual(['text', 'weather']);
        showing('Weather');
        expect(board.active).toBe('weather');
    });

    it('goes back to the app on the panel when a list from meanwhile failed too', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000, lost: true }];
        answers[`GET ${APPS}`] = [{ lost: true }, { lost: true }];
        show('Text');
        await pass();
        await restarted();
        await pass(1000);
        showing('Clock');
        expect(alerts()).toEqual([expect.stringContaining("Couldn't reach the controller")]);
    });

    it('skips the ones in between', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000 }];
        for (const name of ['Text', 'Weather', 'Clock']) {
            show(name);
            await pass();
        }
        await pass(1000);
        expect(switches()).toEqual(['text', 'clock']);
        showing('Clock');
    });

    it('only tells about the last one', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000, status: 400 }];
        show('Text');
        await pass();
        show('Weather');
        await pass(1100);
        expect(alerts()).toEqual([]);
        showing('Weather');
    });

    it('isn\'t undone by a list from meanwhile', async () => {
        answers['POST /api/apps/active'] = [{ after: 1000 }];
        show('Text');
        await pass();
        // The switch is still on its way there
        board.active = 'clock';
        answers[`GET ${APPS}`] = [{}, { after: 1500 }];
        await restarted();
        await restarted();
        board.active = 'text';
        await pass(2000);
        showing('Text');
    });
});

describe('restarting', () => {
    it('shows a single notice, in a live region that was there before', async () => {
        const region = find('main > [role=status]');
        expect(region.textContent!.trim()).toBe('');
        await tab('Settings');
        await click('Restart controller');
        await confirm('Restart');
        expect(region.textContent).toContain('Restarting');
        answers[`GET ${APPS}`] = [{ lost: true }, { lost: true }];
        await tab('Apps');
        expect(alerts()).toEqual([]);
        restartStore.notice = null;
        await pass();
        // Told once nothing else explains it, with a retry also inside an app's page
        expect(alerts()).toEqual([expect.stringContaining("Couldn't reach the controller")]);
    });

    it('offers to load the apps again inside an app\'s page', async () => {
        await openText();
        answers[`GET ${APPS}`] = [{ status: 503 }];
        await restarted();
        expect(alerts()).toEqual([expect.stringContaining("Couldn't load the apps")]);
        await click('Try again');
        expect(alerts()).toEqual([]);
    });

    it('may be under way when the answer to a join got lost', async () => {
        await tab('Settings');
        await openWifi('Attic');
        answers[`POST ${WIFI}`] = [{ lost: true }];
        await join();
        expect(page()).toContain('The controller may be restarting');
        expect(page()).toContain('another network');
        answers[`GET ${WIFI}/scan`] = [{ lost: true }];
        await pass(2000);
        expect(alerts()).toEqual([]);
        expect(value(NETWORK)).toBe('Attic');
        expect(find<HTMLButtonElement>('button', 'Join network').disabled).toBe(true);

        // It wasn't
        await pass(10_000);
        expect(alerts()).toEqual([expect.stringContaining("Couldn't join Attic")]);
        expect(value(NETWORK)).toBe('Attic');
        expect(find<HTMLButtonElement>('button', 'Join network').disabled).toBe(false);

        // Trying again replaces it, whatever comes of that
        answers[`POST ${WIFI}`] = [{ status: 503 }];
        await join();
        expect(alerts()).toEqual([expect.stringContaining('Error 503')]);
    });

    it('can be dismissed once it turns out that it wasn\'t', async () => {
        await tab('Settings');
        answers['POST /api/system/restart'] = [{ lost: true }];
        await click('Restart controller');
        await confirm('Restart');
        await pass(10_000);
        expect(alerts()).toEqual([expect.stringContaining("The controller didn't restart")]);
        await click('Dismiss');
        expect(alerts()).toEqual([]);
    });

    it('says when the controller holds it back', async () => {
        await tab('Settings');
        await click('Restart controller');
        await confirm('Restart');
        await pass(10_000);
        expect(page()).toContain('Waiting to restart');
    });

    it.each([
        { name: 'Status', path: STATUS },
        { name: 'Settings', path: CONFIG },
    ])('explains what doesn\'t load meanwhile: $name', async ({ name, path }) => {
        restartStore.notice = { title: 'Restarting', message: '' };
        answers[`GET ${path}`] = [{ lost: true }];
        await tab(name);
        expect(alerts()).toEqual([]);
        restartStore.notice = null;
        await pass();
        expect(alerts()).toEqual([expect.stringContaining("Couldn't reach the controller")]);
    });

    it('doesn\'t reload the page over a network that\'s being typed', async () => {
        await tab('Settings');
        await openWifi('Attic');
        board.version = 'v1.1.0';
        await restarted();
        expect(reload).not.toHaveBeenCalled();
        expect(value(NETWORK)).toBe('Attic');
    });

    it.each([
        { path: WIFI, act: async () => { await openWifi('Attic'); await join(); }, title: "Couldn't join Attic" },
        { path: WIFI + '/forget', act: async () => { await click('Forget network'); await confirm('Forget'); }, title: "Couldn't forget the network" },
        { path: '/api/system/restart', act: async () => { await click('Restart controller'); await confirm('Restart'); }, title: "The controller didn't restart" },
    ])('is refused for good with an HTTP error: $path', async ({ path, act, title }) => {
        answers[`POST ${path}`] = [{ status: 503 }];
        await tab('Settings');
        await act();
        expect(alerts()).toEqual([expect.stringContaining(title)]);
        expect(restartStore.notice).toBeNull();
    });
});

describe('Firmware', () => {
    const NEW = 'input[autocomplete=new-password]', INSTALL = 'input[placeholder="Update password"]', CURRENT = 'input[placeholder="Current password"]';

    async function openFirmware() {
        await tab('Settings');
        await click('Firmware');
    }

    async function upload() {
        await pickFile();
        await click('Install file');
        await type(INSTALL, 'password1');
        await confirm('Install');
    }

    async function pickFile() {
        const input = find<HTMLInputElement>('input[type=file]');
        Object.defineProperty(input, 'files', { value: [new File(['x'], 'firmware.bin')] });
        input.dispatchEvent(new Event('change', { bubbles: true }));
        await pass();
    }

    it('remembers the password that was sent, and keeps what was typed since', async () => {
        await openFirmware();
        await click('Change password');
        await type(CURRENT, 'password1');
        await type(NEW, 'password2');
        answers['POST /api/system/update/password'] = [{ after: 1000 }];
        await click('Change password', 'button.btn-primary');
        await type(NEW, 'password3');
        await pass(1000);
        expect(value(CURRENT)).toBe('');
        expect(value(NEW)).toBe('password3');
        await pickFile();
        await click('Install file');
        expect(document.querySelector(INSTALL)).toBeNull();
        await confirm('Install');
        expect(passwords).toEqual(['password2']);
    });

    it('only asks for the password in the dialog, again after a wrong one, and uploads nothing until it\'s right', async () => {
        await openFirmware();
        expect(document.querySelector(INSTALL)).toBeNull();
        answers['POST /api/system/update/verify'] = [{ status: 401 }];
        await upload();
        expect(find('dialog[open] [role=alert]').textContent).toBe('Error 401');
        expect(uploads).toEqual([]);
        await type(INSTALL, 'password2');
        await confirm('Install');
        expect(document.querySelector('dialog[open]')).toBeNull();
        expect(passwords).toEqual(['password2']);
    });

    it('installs a release with the password from the dialog', async () => {
        board.update = { release: { repo: 'a/b', checkIntervalHours: 24, busy: false, job: 'check', checkedSecondsAgo: 60, latest: 'v1.1.0', updateAvailable: true } as UpdateStatus['release'] };
        await openFirmware();
        await click('Install v1.1.0');
        await type(INSTALL, 'password1');
        await confirm('Install');
        expect(sent.map(({ request }) => request)).toContain('POST /api/system/update/release/install');
        expect(document.querySelector('dialog[open]')).toBeNull();
    });

    it('drops the passwords when changing them is cancelled', async () => {
        await openFirmware();
        await click('Change password');
        await type(CURRENT, 'password1');
        await type(NEW, 'password2');
        await click('Cancel');
        await click('Change password');
        expect(value(CURRENT) + value(NEW)).toBe('');
    });

    it('doesn\'t ask again before a slow board has answered', async () => {
        await openFirmware();
        board.update = { state: 'running', size: 100, written: 30 };
        await pass(5000);
        answers[`GET ${UPDATE}`] = [{ after: 5000 }];
        await pass(1000);
        sent = [];
        await pass(4000);
        expect(sent.filter(({ request }) => request === `GET ${UPDATE}`)).toEqual([]);
        await pass(2000);
        expect(sent.length).toBeGreaterThan(0);
    });

    it('closes when its upload is in', async () => {
        await openFirmware();
        await upload();
        uploads[0].finish();
        await pass();
        expect(page()).toContain('Update installed');
        expect(page()).toContain('Restart controller');
    });

    it('leaves a page alone that was opened during the upload', async () => {
        await openFirmware();
        await upload();
        await click('Settings');
        await openWifi('Attic');
        uploads[0].finish();
        await pass();
        expect(page()).toContain('Update installed');
        expect(value(NETWORK)).toBe('Attic');
    });

    it('tells about a failed scan', async () => {
        await tab('Settings');
        await click('Change network');
        answers[`GET ${WIFI}/scan`] = [{ status: 503 }];
        await pass(2000);
        expect(alerts()).toEqual(["Couldn't scan: Error 503"]);
    });

    it('leaves a page alone that was opened during a join', async () => {
        await tab('Settings');
        await openWifi('Attic');
        answers[`POST ${WIFI}`] = [{ after: 1000 }];
        await join();
        await click('Settings');
        await openWifi('Garage');
        await pass(1000);
        expect(page()).toContain('Joining Attic');
        expect(value(NETWORK)).toBe('Garage');
    });

    it('only closes over an update that finished since it opened', async () => {
        board.update = { state: 'installed', source: 'network' };
        await openFirmware();
        await pass(6000);
        expect(page()).toContain('App slot');
        restartStore.notice = null;
        board.update = {};
        await pass(6000);
        board.update = { state: 'installed', source: 'network' };
        await pass(6000);
        expect(page()).toContain('Restart controller');
        expect(page()).toContain('Update installed');
    });

    it('notices the restart after an update that went by unseen', async () => {
        await openFirmware();
        // The board restarts right after saying so, runs the same version again, and the answer takes 9 seconds
        board.update = { state: 'installed', source: 'network' };
        answers[`GET ${UPDATE}`] = [{ after: 9000 }, ...Array.from({ length: 9 }, () => ({ after: 9900, lost: true }))];
        await pass(5000);
        // Requests take 1.5 seconds to get there, so it has been up that much longer when it answers one
        board.bootedAt = Date.now() - 1500;
        board.update = {};
        await pass(9100);
        expect(page()).toContain('Update installed');
        await pass(5000);
        expect(page()).not.toContain('Update installed');
        expect(restartStore.returns).toBe(1);
    });

    it('doesn\'t call a failed release check a failed update', async () => {
        await openFirmware();
        answers['POST /api/system/update/release/check'] = [{ status: 503 }];
        await click('Check now');
        expect(alerts()).toEqual(["Couldn't check for updates: Error 503"]);
    });
});

describe('logs', () => {
    const log = () => find('main pre[aria-label=Log]').textContent;

    async function openLogs() {
        await tab('Status');
        await click('Logs and restarts');
    }

    it('follows the log', async () => {
        await openLogs();
        expect(log()).toBe('  0.001 Booted\n');
        board.log += '  5.000 Active app: weather\n';
        await pass(2500);
        expect(log()).toBe('  0.001 Booted\n  5.000 Active app: weather\n');
    });

    it('goes on after the board restarted, and tells why it did', async () => {
        await openLogs();
        expect(page()).toContain('Nothing is known about the time before');
        board.boot = 2;
        board.log = '  0.002 Booted again, with more in the log than before\n';
        board.resets.unshift({
            reason: 'TASK_WATCHDOG', fault: true, ranSeconds: 5400, version: 'v1.0.0', app: 'weather', heapFree: 2048,
            crash: { what: 'A task took too long', task: 'apps-http', otherTask: 'loopTask', core: 0, backtrace: ['0x42001234'] },
        });
        await pass(2500);
        expect(log()).toBe('  0.001 Booted\n--- The controller restarted ---\n  0.002 Booted again, with more in the log than before\n');
        for (const text of ['Task watchdog', 'after 01:30:00', 'showing weather', 'in task apps-http on core 0', '0x42001234']) expect(page()).toContain(text);
    });

    it('stops asking once it is closed', async () => {
        await openLogs();
        await click('Status');
        expect(find('main h1').textContent).toBe('Status');
        const fetch = vi.fn(answer);
        vi.stubGlobal('fetch', fetch);
        await pass(10_000);
        expect(fetch.mock.calls.filter(([url]) => url.startsWith(LOG))).toEqual([]);
    });
});
