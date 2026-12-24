import {describe, expect, it} from 'vitest';
import type {ApiResponse} from '../src/lib/api';
import {keepEdits, requestFailure, saveFailure, settleForm, settleSwitch} from '../src/lib/failures';
import type {AppsState, SystemConfig} from '../src/lib/interfaces';

const ok = <T>(data: T): ApiResponse<T> => ({ data, error: null });
const failed = (status: number, error: string): ApiResponse<any> => ({ data: null, error, status });

const saved = ok({ result: 'success' });
const notSaved = failed(500, "Applied, but couldn't be saved: it's lost at the next restart");
const refused = failed(400, 'id and config are required');
const noAnswer: ApiResponse<any> = { data: null, error: 'Failed to fetch' };

describe('requestFailure', () => {
    it('only blames the connection when the board gave no answer', () => {
        expect(requestFailure(noAnswer, "Couldn't load the settings"))
            .toEqual({ title: "Couldn't reach the controller", message: 'Failed to fetch' });
        expect(requestFailure(failed(503, 'Server Error: 503'), "Couldn't load the settings"))
            .toEqual({ title: "Couldn't load the settings", message: 'Server Error: 503' });
    });

    it('clears once a retry works', () => {
        expect(requestFailure(ok({}), "Couldn't load the settings")).toBeNull();
    });
});

describe('settleSwitch', () => {
    const text = { id: 'text', name: 'Text' };
    const board = (active: string) => ok<AppsState>({ active, apps: [] });

    it('follows the board when the switch was applied but not saved', () => {
        expect(settleSwitch(notSaved, text, 'clock', board('text'))).toEqual({
            active: 'text', failure: { title: "The change wasn't saved", message: notSaved.error }
        });
    });

    it('goes by the answer to the switch when the board can\'t be read afterwards', () => {
        expect(settleSwitch(notSaved, text, 'clock', failed(503, 'Server Error: 503')).active).toBe('text');
        expect(settleSwitch(failed(404, 'unknown app'), text, 'clock', noAnswer)).toEqual({
            active: 'clock', failure: { title: "Couldn't show Text", message: 'unknown app' }
        });
    });

    it('goes back to the previous app when refused or unreachable', () => {
        expect(settleSwitch(failed(404, 'unknown app'), text, 'clock', board('clock'))).toEqual({
            active: 'clock', failure: { title: "Couldn't show Text", message: 'unknown app' }
        });
        expect(settleSwitch(noAnswer, text, 'clock', noAnswer)).toEqual({
            active: 'clock', failure: { title: "Couldn't reach the controller", message: 'Failed to fetch' }
        });
    });

    it('follows the board when only the answer was lost', () => {
        const settled = settleSwitch(noAnswer, text, 'clock', board('text'));
        expect(settled.active).toBe('text');
        expect(settled.failure.title).toBe('The change may not be saved');
    });
});

describe('saveFailure', () => {
    it('tells an unsaved change from an unreachable board', () => {
        expect(saveFailure(notSaved, ok({}))).toEqual({ title: "Settings weren't saved", message: notSaved.error });
        expect(saveFailure(notSaved, noAnswer).title).toBe("Settings weren't saved");
        expect(saveFailure(noAnswer, ok({})).title).toBe('Settings may not be saved');
        expect(saveFailure(noAnswer, noAnswer).title).toBe("Couldn't reach the controller");
    });
});

describe('settleForm', () => {
    const before = { text: 'Hello', speed: 5, color: '#FF0000' };
    const sent = { text: 'Bonjour', speed: 99, color: '#FF0000' };
    // The board brings the speed back in range
    const applied = { text: 'Bonjour', speed: 10, color: '#FF0000' };

    it('takes what the board applied, saved or not', () => {
        expect(settleForm(saved, sent, sent, before, applied)).toEqual(applied);
        expect(settleForm(notSaved, sent, sent, before, applied)).toEqual(applied);
    });

    it('takes a correction back to the old value after a save', () => {
        expect(settleForm(saved, sent, sent, before, before)).toEqual(before);
    });

    it('keeps what was typed when the board didn\'t take it', () => {
        expect(settleForm(refused, sent, sent, before, before)).toEqual(sent);
        expect(settleForm(noAnswer, sent, sent, before, before)).toEqual(sent);
    });

    it('keeps refused edits even if another browser changed the same setting', () => {
        const other = { text: 'Hallo', speed: 7, color: '#00FF00' };
        expect(settleForm(refused, sent, sent, before, other)).toEqual({ ...sent, color: '#00FF00' });
    });

    it('keeps edits made while the save was underway', () => {
        const typed = { ...sent, text: 'Bonjour!' };
        expect(settleForm(notSaved, typed, sent, before, applied)).toEqual({ ...applied, text: 'Bonjour!' });
        expect(settleForm(saved, typed, sent, before, applied)).toEqual({ ...applied, text: 'Bonjour!' });
    });

    it('handles the nested system settings', () => {
        const old: SystemConfig = { debug: false, timezone: 'UTC0', display: { brightness: 40, doubleBuffer: false, orientation: 'auto' } };
        const edited: SystemConfig = { ...old, timezone: 'JST-9', display: { ...old.display, brightness: 90 } };
        // In the order the board writes them: the form compares the two as JSON
        expect(JSON.stringify(settleForm(notSaved, edited, edited, old, edited))).toBe(JSON.stringify(edited));
        expect(settleForm(refused, edited, edited, old, old)).toEqual(edited);
    });
});

describe('keepEdits', () => {
    it('follows the board except for what was edited', () => {
        expect(keepEdits({ a: 1, b: 9 }, { a: 1, b: 2 }, { a: 3, b: 4 })).toEqual({ a: 3, b: 9 });
    });
});
