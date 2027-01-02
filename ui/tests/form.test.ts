import {describe, expect, it, vi} from 'vitest';
import type {ApiResponse} from '../src/lib/api';
import {SettingsForm} from '../src/lib/services/form.svelte';

const ok = <T>(data: T): ApiResponse<T> => ({ data, error: null });
const failed = (status?: number): ApiResponse<any> => ({ data: null, error: 'Why', status });

const saved = ok({ result: 'success' });
const old = { debug: false, timezone: 'UTC0', display: { brightness: 40, orientation: 'auto' } };
type Settings = typeof old;
const withBrightness = (brightness: number): Settings => ({ ...old, display: { ...old.display, brightness } });

function open(): SettingsForm<Settings> {
    const form = new SettingsForm<Settings>();
    form.sync(old);
    return form;
}

// Saves brightness 100. The page passes on what the board answers (reread) before the save knows about it,
// as App.svelte does; during runs while the change is under way
async function saveBrightness(form: SettingsForm<Settings>, change: ApiResponse<any>, reread: ApiResponse<Settings>,
                              during = () => {}): Promise<boolean> {
    form.values!.display.brightness = 100;
    return form.save(async () => {
        during();
        return change;
    }, async (_change, applied) => {
        const board = reread.data ?? applied;
        if (board) form.sync(board);
        return reread;
    });
}

describe('a list', () => {
    type List = { apps: { id: string, seconds: number }[] };
    const list = (...ids: string[]): List => ({ apps: ids.map(id => ({ id, seconds: 30 })) });
    function openList(...ids: string[]) {
        const form = new SettingsForm<List>();
        form.sync(list(...ids));
        return form;
    }

    it('follows the board until it\'s edited, and is then kept as a whole', () => {
        const form = openList('a', 'b');
        form.sync(list('b'));
        expect(form.values).toEqual(list('b'));
        form.values!.apps.push({ id: 'c', seconds: 30 });
        form.sync(list('a'));
        expect(form.values).toEqual(list('b', 'c'));
        expect(form.dirty).toBe(true);
    });

    it('takes what the board corrected', async () => {
        const form = openList('a');
        form.values!.apps.push({ id: 'gone', seconds: 1 });
        await form.save(async () => ok({}), async () => ok(list('a')));
        expect(form.values).toEqual(list('a'));
        expect(form.dirty).toBe(false);
    });
});

describe('editing a setting back while it\'s being saved', () => {
    const cases: { name: string, change: ApiResponse<any>, reread: ApiResponse<Settings>, board: number }[] = [
        { name: 'saved', change: saved, reread: ok(withBrightness(100)), board: 100 },
        { name: 'saved, board can\'t be read', change: saved, reread: failed(), board: 100 },
        { name: 'applied but not saved', change: failed(500), reread: ok(withBrightness(100)), board: 100 },
        { name: 'applied but not saved, board can\'t be read', change: failed(500), reread: failed(503), board: 100 },
        { name: 'answer lost', change: failed(), reread: ok(withBrightness(100)), board: 100 },
        { name: 'refused', change: failed(400), reread: ok(old), board: 40 },
        { name: 'unreachable', change: failed(), reread: failed(), board: 40 },
    ];
    it.each(cases)('keeps the edit: $name', async ({ change, reread, board }) => {
        const form = open();
        await saveBrightness(form, change, reread, () => { form.values!.display.brightness = 40; });
        expect(form.values!.display.brightness).toBe(40);
        expect(form.board!.display.brightness).toBe(board);
        // Reading the board again later changes nothing
        form.sync(withBrightness(board));
        expect(form.values!.display.brightness).toBe(40);
        expect(form.dirty).toBe(board !== 40);
    });
});

describe('SettingsForm', () => {
    it('is clean after a save, even if the board couldn\'t be read or saved it', async () => {
        for (const [change, reread] of [[saved, failed()], [failed(500), failed()], [failed(500), ok(withBrightness(100))]]) {
            const form = open();
            expect(await saveBrightness(form, change, reread)).toBe(change.error === null);
            expect(form.failure?.title).toBe(change.error === null ? undefined : "Settings weren't saved");
            expect(form.dirty).toBe(false);
            form.revert();
            expect(form.values).toEqual(withBrightness(100));
        }
    });

    it('takes the board\'s corrections of an applied change, but not over later edits', async () => {
        for (const change of [saved, failed(500)]) {
            const form = open();
            form.values!.timezone = 'jst-9';
            await saveBrightness(form, change, ok({ ...withBrightness(80), timezone: 'JST-9' }), () => { form.values!.debug = true; });
            expect(form.values).toEqual({ ...withBrightness(80), timezone: 'JST-9', debug: true });
        }
    });

    it('takes a correction back to the old value', async () => {
        const form = open();
        await saveBrightness(form, saved, ok(old));
        expect(form.values).toEqual(old);
    });

    it('keeps what was typed when refused or unanswered, even if another browser changed the same setting', async () => {
        for (const change of [failed(400), failed()]) {
            const form = open();
            await saveBrightness(form, change, ok({ ...withBrightness(70), debug: true }));
            // Nobody edited debug here, so it follows the board
            expect(form.values).toEqual({ ...withBrightness(100), debug: true });
            form.revert();
            expect(form.values).toEqual({ ...withBrightness(70), debug: true });
        }
    });

    it('is clean when only the answer got lost', async () => {
        const form = open();
        await saveBrightness(form, failed(), ok(withBrightness(100)));
        expect(form.dirty).toBe(false);
        expect(form.failure!.title).toBe('Settings may not be saved');
    });

    it('ignores values that were asked for before it saved', async () => {
        const form = open();
        const askedAt = Date.now() - 1;
        await saveBrightness(form, saved, ok(withBrightness(100)));
        form.sync(old, askedAt);
        expect(form.values).toEqual(withBrightness(100));
    });

    it('says that a restart lost a change the board couldn\'t save', async () => {
        const form = open();
        await saveBrightness(form, failed(500), ok(withBrightness(100)));
        expect(form.retry).toBe(true);
        form.restarted();
        form.sync(old);
        expect(form.failure?.title).toBe('Your last change was lost');
        expect(form.values).toEqual(old);
        expect(form.dirty || form.retry).toBe(false);
        form.restarted();
        expect(form.failure).toBeNull();
    });

    it('only calls a change lost if the board no longer has it', async () => {
        // Something else that was saved later saved it as well. Another browser changed the timezone meanwhile
        for (const change of [failed(500), failed()]) for (const lost of [false, true]) {
            const form = open();
            await saveBrightness(form, change, ok(withBrightness(100)));
            form.restarted();
            expect(form.failure).toBeNull();
            form.sync({ ...withBrightness(lost ? 40 : 100), timezone: 'JST-9' });
            expect(form.failure?.title).toBe(lost ? 'Your last change was lost' : undefined);
        }
    });

    it('doesn\'t save after a restart until the board\'s values are read again', async () => {
        const form = open();
        const askedAt = Date.now() - 1;
        await saveBrightness(form, failed(500), ok(withBrightness(100)));
        form.restarted();
        form.values!.debug = true;
        const send = vi.fn(async () => saved);
        const save = () => form.save(send, async () => ok({ ...old, debug: true }));
        expect(await save()).toBe(false);
        // From before the restart
        form.sync(withBrightness(100), askedAt);
        expect(await save()).toBe(false);
        expect(send).not.toHaveBeenCalled();
        form.sync(old);
        expect(await save()).toBe(true);
        expect(send).toHaveBeenCalledWith({ ...old, debug: true });
    });

    it('goes by what the board has after a restart during a save', async () => {
        const form = open();
        form.values!.display.brightness = 100;
        let finish!: (answer: ApiResponse<Settings>) => void;
        const save = form.save(async () => failed(500), () => new Promise(resolve => finish = resolve));
        await Promise.resolve();
        form.restarted();
        form.sync(old);
        // The board didn't answer this one any more
        finish(failed());
        expect(await save).toBe(false);
        expect(form.board).toEqual(old);
        expect(form.values).toEqual(withBrightness(100));
        expect(form.dirty).toBe(true);
        expect(await form.save(async () => saved, async () => ok(withBrightness(100)))).toBe(true);
        expect(form.dirty).toBe(false);
    });

    it('forgets a failed save once there is nothing left to save', async () => {
        const form = open();
        await saveBrightness(form, failed(), failed());
        form.sync(old);
        expect(form.failure).not.toBeNull();
        // It got there after all
        form.sync(withBrightness(100));
        expect(form.failure).toBeNull();
        expect(form.retry).toBe(false);
        // But the board still has to save this one
        await saveBrightness(form, failed(500), ok(withBrightness(100)));
        form.sync(withBrightness(100));
        expect(form.retry).toBe(true);
    });

    it('drops other failures after a restart, and keeps what was typed', async () => {
        for (const change of [failed(400), failed()]) {
            const form = open();
            await saveBrightness(form, change, ok(old));
            form.restarted();
            expect(form.failure).toBeNull();
            expect(form.values).toEqual(withBrightness(100));
        }
        // Saved in the end, so nothing is lost
        const form = open();
        await saveBrightness(form, failed(500), ok(withBrightness(100)));
        await saveBrightness(form, saved, ok(withBrightness(100)));
        form.restarted();
        expect(form.failure).toBeNull();
    });

    it('follows the board except for edits', () => {
        const form = open();
        form.values!.debug = true;
        form.sync({ ...withBrightness(70), timezone: 'JST-9' });
        expect(form.values).toEqual({ ...withBrightness(70), timezone: 'JST-9', debug: true });
    });

    it('doesn\'t send old values back from a page opened during another one\'s save', async () => {
        const first = open();
        const second = open();
        await saveBrightness(first, saved, ok(withBrightness(100)));
        second.sync(first.board!);
        expect(second.dirty).toBe(false);
        expect(second.values).toEqual(withBrightness(100));
    });
});
