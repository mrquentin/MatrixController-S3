import type {ApiResponse} from "$lib/api";
import type {AppInfo, AppsState} from "$lib/interfaces";

// What to show after a request failed. A failed change may still have taken effect: the board answers
// 500 when it applied one but couldn't save it, and an answer can get lost on the way. So the UI reads
// the board's state again after every failed change, and these work out what that means.

export interface Failure {
    title: string;
    message: string;
}

const UNREACHABLE = "Couldn't reach the controller";
const APPLIED_NOT_SAVED = 500;

function answered(response: ApiResponse<unknown>): boolean {
    return response.data !== null || response.status !== undefined;
}

// Whether the board took a change, saved or not
export function wasApplied(change: ApiResponse<unknown>): boolean {
    return change.error === null || change.status === APPLIED_NOT_SAVED;
}

// title is for when the board did answer, with an error
export function requestFailure(response: ApiResponse<unknown>, title: string): Failure | null {
    if (response.error === null) return null;
    return { title: answered(response) ? title : UNREACHABLE, message: response.error };
}

// After switching to another app failed: which app to show as active, and what to tell.
// before is the app that was on the panel, current the board's state read after the failure
export function settleSwitch(change: ApiResponse<unknown>, wanted: Pick<AppInfo, 'id' | 'name'>, before: string | null,
                             current: ApiResponse<AppsState>): { active: string | null, failure: Failure } {
    const active = current.data ? current.data.active
        : wasApplied(change) ? wanted.id : before;
    const title = !answered(change) && !answered(current) ? UNREACHABLE
        : active !== wanted.id ? `Couldn't show ${wanted.name}`
        : answered(change) ? "The change wasn't saved" : "The change may not be saved";
    return { active, failure: { title, message: change.error ?? '' } };
}

// After saving settings failed. current is the board's state read after the failure
export function saveFailure(change: ApiResponse<unknown>, current: ApiResponse<unknown>): Failure {
    const title = answered(change) ? "Settings weren't saved"
        : answered(current) ? "Settings may not be saved" : UNREACHABLE;
    return { title, message: change.error ?? '' };
}
