import {describe, expect, it} from 'vitest';
import type {ApiResponse} from '../src/lib/api';
import {requestFailure, saveFailure, settleSwitch} from '../src/lib/failures';
import type {AppsState} from '../src/lib/interfaces';

const ok = <T>(data: T): ApiResponse<T> => ({ data, error: null });
const failed = (status: number, error: string): ApiResponse<any> => ({ data: null, error, status });

const notSaved = failed(500, "Applied, but couldn't be saved: it's lost at the next restart");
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
    const board = (active: string) => ok<AppsState>({ active, rotation: { enabled: false, apps: [] }, apps: [] });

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
