import {untrack} from "svelte";
import type {ApiResponse} from "$lib/api";
import {saveFailure, wasApplied, type Failure} from "$lib/failures";
import type {AppConfig, SystemConfig} from "$lib/interfaces";
import {trackEdits} from "$lib/services/firmware.svelte";

function copy<T>(source: T): T {
    return JSON.parse(JSON.stringify(source));
}

// The form's values once the board's were read: fields nobody edited follow the board. Settings may be nested
//   typed:  in the form now
//   sent:   in the form when it was saved
//   before: the board's values back then
function merge(typed: any, sent: any, before: any, board: any): any {
    if (typeof board === 'object' && board !== null) {
        return Object.fromEntries(Object.keys(board).map(key =>
            [key, merge(typed?.[key], sent?.[key], before?.[key], board[key])]));
    }
    return typed === sent && sent === before ? board : typed;
}

// Settings being edited, and the board's values behind them
export class SettingsForm<T extends object> {
    values = $state<T | null>(null);
    // What Revert goes back to
    board = $state<T | null>(null);
    failure = $state<Failure | null>(null);
    // The failed save can be tried again, even without edits
    retry = $state(false);

    private saving = false;
    private savedAt = 0;
    // The board has a change that it couldn't save
    private unsaved = false;

    get dirty(): boolean {
        return JSON.stringify(this.values) !== JSON.stringify(this.board);
    }

    // Takes the board's values whenever they were read, and keeps edits. Not if a save may have changed
    // them since they were asked for: save() takes them itself once it knows how that went
    sync(source: T, askedAt = Date.now()): void {
        const board = copy(source);
        untrack(() => {
            if (this.saving || askedAt < this.savedAt) return;
            this.values = this.values ? merge(this.values, this.board, this.board, board) : board;
            this.board = copy(board);
        });
    }

    // read gets the board's values after the change. applied: what was sent, if the board took it
    async save<R>(send: (values: T) => Promise<ApiResponse<R>>,
                  read: (change: ApiResponse<R>, applied?: T) => Promise<ApiResponse<T>>): Promise<boolean> {
        if (!this.values || this.saving) return false;
        const before = this.board;
        const sent = copy(this.values);
        this.failure = null;
        this.retry = false;
        this.saving = true;

        const change = await send(sent);
        const applied = wasApplied(change) ? sent : undefined;
        const current = await read(change, applied);
        const board = current.data ?? applied;
        if (board) {
            // Applied: whatever differs from what was sent is a correction by the board
            this.values = merge(this.values, sent, applied ?? before, board);
            this.board = copy(board);
        }
        this.retry = change.error !== null;
        if (this.retry) this.failure = saveFailure(change, current);
        if (applied) this.unsaved = this.retry;
        this.saving = false;
        this.savedAt = Date.now();
        return !this.retry;
    }

    revert(): void {
        this.values = this.board && copy(this.board);
        this.failure = null;
        this.retry = false;
    }

    // The board is back with what it had saved
    restarted(): void {
        if (this.saving) return;
        this.failure = this.unsaved ? {
            title: "Your last change was lost",
            message: "The controller restarted before it could be saved",
        } : null;
        this.retry = this.unsaved = false;
    }
}

// They outlive their pages, so edits and a failed save are still there when one is opened again
export const forms = new Map<string, SettingsForm<any>>();

function open<T extends object>(id: string): SettingsForm<T> {
    let form = forms.get(id);
    if (!form) {
        const created = form = new SettingsForm<T>();
        forms.set(id, created);
        trackEdits(() => created.dirty);
    }
    return form;
}

export const appForm = (id: string) => open<AppConfig>(`app ${id}`);
export const settingsForm = open<SystemConfig>('settings');
