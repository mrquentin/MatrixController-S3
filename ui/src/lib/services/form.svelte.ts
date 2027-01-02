import {untrack} from "svelte";
import type {ApiResponse} from "$lib/api";
import {saveFailure, wasApplied, type Failure} from "$lib/failures";
import type {AppConfig, AppRotation, SystemConfig} from "$lib/interfaces";
import {trackEdits} from "$lib/services/firmware.svelte";

function copy<T>(source: T): T {
    return JSON.parse(JSON.stringify(source));
}

const isSame = (a: any, b: any) => JSON.stringify(a) === JSON.stringify(b);

// The form's values once the board's were read: fields nobody edited follow the board. Settings may be nested
//   typed:  in the form now
//   sent:   in the form when it was saved
//   before: the board's values back then
function merge(typed: any, sent: any, before: any, board: any): any {
    // A list is edited as a whole
    if (Array.isArray(board)) return isSame(typed, sent) && isSame(sent, before) ? board : typed;
    if (typeof board === 'object' && board !== null) {
        return Object.fromEntries(Object.keys(board).map(key =>
            [key, merge(typed?.[key], sent?.[key], before?.[key], board[key])]));
    }
    return typed === sent && sent === before ? board : typed;
}

// Whether something that a change set isn't what the board has now
function isLost(before: any, change: any, board: any): boolean {
    if (Array.isArray(change)) return !isSame(change, before) && !isSame(change, board);
    if (typeof change === 'object' && change !== null) {
        return Object.keys(change).some(key => isLost(before?.[key], change[key], board?.[key]));
    }
    return change !== before && change !== board;
}

// Settings being edited, and the board's values behind them
export class SettingsForm<T extends object> {
    values = $state<T | null>(null);
    // What Revert goes back to
    board = $state<T | null>(null);
    failure = $state<Failure | null>(null);
    // The failed save can be tried again, even without edits
    retry = $state(false);

    // The board restarted, and its values weren't read since. It may have lost some that this would send back
    outdated = $state(false);

    // The save under way, if any
    private saving: object | null = null;
    // When the board last changed: values asked for before that may be old
    private changedAt = 0;
    // A change the board took but may not have saved
    private unsaved: { before: T, change: T } | null = null;

    get dirty(): boolean {
        return JSON.stringify(this.values) !== JSON.stringify(this.board);
    }

    // Takes the board's values whenever they were read, and keeps edits. Not if a save may have changed
    // them since they were asked for: save() takes them itself once it knows how that went
    sync(source: T, askedAt = Date.now()): void {
        const board = copy(source);
        untrack(() => {
            if (this.saving || (this.values && askedAt < this.changedAt)) return;
            this.values = this.values ? merge(this.values, this.board, this.board, board) : board;
            this.board = copy(board);
            if (this.outdated) {
                this.outdated = false;
                const { unsaved } = this;
                this.unsaved = null;
                // Saving something else later may have saved it as well
                if (unsaved && isLost(unsaved.before, unsaved.change, board)) this.failure = {
                    title: "Your last change was lost",
                    message: "The controller restarted before it could be saved",
                };
            } else if (this.retry && !this.unsaved && !this.dirty) {
                // There's nothing left to save
                this.failure = null;
                this.retry = false;
            }
        });
    }

    // read gets the board's values after the change. applied: what was sent, if the board took it
    async save<R>(send: (values: T) => Promise<ApiResponse<R>>,
                  read: (change: ApiResponse<R>, applied?: T) => Promise<ApiResponse<T>>): Promise<boolean> {
        if (!this.values || !this.board || this.saving || this.outdated) return false;
        const before = this.board;
        const sent = copy(this.values);
        this.failure = null;
        this.retry = false;
        const save = this.saving = {};

        const change = await send(sent);
        const applied = wasApplied(change) ? sent : undefined;
        const current = await read(change, applied);
        // The board has restarted since, and what it has now is read instead. The edits are still there
        if (this.saving !== save) return false;
        const board = current.data ?? applied;
        if (board) {
            // Applied: whatever differs from what was sent is a correction by the board
            this.values = merge(this.values, sent, applied ?? before, board);
            this.board = copy(board);
        }
        this.retry = change.error !== null;
        if (this.retry) this.failure = saveFailure(change, current);
        // It also took the change if only its answer got lost
        const taken = applied || (change.status === undefined && JSON.stringify(sent) === JSON.stringify(current.data));
        if (!this.retry) this.unsaved = null;
        else if (taken && board) this.unsaved = { before: this.unsaved?.before ?? before, change: copy(board) };
        this.saving = null;
        this.changedAt = Date.now();
        return !this.retry;
    }

    revert(): void {
        this.values = this.board && copy(this.board);
        this.failure = null;
        this.retry = false;
    }

    // The board is back with what it had saved. What that is shows once its values are read again
    restarted(): void {
        if (!this.values) return;
        this.saving = null;
        this.failure = null;
        this.retry = false;
        this.outdated = true;
        this.changedAt = Date.now();
    }
}

// They outlive their pages, so edits and a failed save are still there when one is opened again
export const forms = new Map<string, SettingsForm<any>>();
const untrackEdits = new Map<string, () => void>();

function open<T extends object>(id: string): SettingsForm<T> {
    let form = forms.get(id);
    if (!form) {
        const created = form = new SettingsForm<T>();
        forms.set(id, created);
        untrackEdits.set(id, trackEdits(() => created.dirty));
    }
    return form;
}

const APP = 'app ';
export const appForm = (id: string) => open<AppConfig>(APP + id);
export const settingsForm = open<SystemConfig>('settings');
// Without whether it's on, which applies at once
export const rotationForm = open<Pick<AppRotation, 'apps'>>('rotation');

// Drops an app's form, with its edits
export function dropAppForm(app: string): void {
    const id = APP + app;
    forms.delete(id);
    untrackEdits.get(id)?.();
    untrackEdits.delete(id);
}

// Drops the forms of apps that were removed, or that other firmware no longer has. Nobody can get to their
// edits anymore
export function keepAppForms(ids: string[]): void {
    for (const id of [...forms.keys()]) {
        if (id.startsWith(APP) && !ids.includes(id.slice(APP.length))) dropAppForm(id.slice(APP.length));
    }
}
