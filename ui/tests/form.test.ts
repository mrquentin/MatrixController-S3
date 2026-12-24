import {describe, expect, it} from 'vitest';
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

function dirty(form: SettingsForm<Settings>): boolean {
    return JSON.stringify(form.values) !== JSON.stringify(form.board);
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
        form.sync(reread.data ?? applied);
        return reread;
    });
}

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
        expect(dirty(form)).toBe(board !== 40);
    });
});

describe('SettingsForm', () => {
    it('is clean after a save, even if the board couldn\'t be read or saved it', async () => {
        for (const [change, reread] of [[saved, failed()], [failed(500), failed()], [failed(500), ok(withBrightness(100))]]) {
            const form = open();
            expect(await saveBrightness(form, change, reread)).toBe(change.error === null);
            expect(form.failure?.title).toBe(change.error === null ? undefined : "Settings weren't saved");
            expect(dirty(form)).toBe(false);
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
        expect(dirty(form)).toBe(false);
        expect(form.failure!.title).toBe('Settings may not be saved');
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
        expect(dirty(second)).toBe(false);
        expect(second.values).toEqual(withBrightness(100));
    });
});
