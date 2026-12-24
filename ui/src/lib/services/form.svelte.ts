import {untrack} from "svelte";
import type {ApiResponse} from "$lib/api";
import {saveFailure, wasApplied, type Failure} from "$lib/failures";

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

    private saving = false;

    // Takes the board's values whenever they were read, and keeps edits. Not during a save, which may have
    // changed them: save() does it once it knows how that went
    sync(source: T | undefined): void {
        if (!source) return;
        const board = copy(source);
        untrack(() => {
            if (this.saving) return;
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
        if (change.error !== null) this.failure = saveFailure(change, current);
        this.saving = false;
        return change.error === null;
    }

    revert(): void {
        this.values = this.board && copy(this.board);
        this.failure = null;
    }
}
