import {apiRequest} from "$lib/api";
import {ENDPOINTS} from "$lib/config";
import {requestFailure, settleSwitch, wasApplied, type Failure} from "$lib/failures";
import type {AppInfo, AppsState} from "$lib/interfaces";
import {inOrder} from "$lib/order";
import {busyStore} from "$lib/services/busy.svelte";
import {appForm, dropAppForm, keepAppForms} from "$lib/services/form.svelte";

// The apps and which one is on the panel. Outlives the Apps page, as a switch can still be under way
// when that is closed and opened again
class AppsStore {
    state = $state<AppsState | null>(null);
    failure = $state<Failure | null>(null);
    // The board's state couldn't be read, so what's shown may be out of date
    stale = $state(false);

    // Counts when a switch starts and when it's through. Only the latest one decides what's shown as active
    private latest = 0;
    // Switches are sent one after another, or the board could end up with the wrong one
    private switching: Promise<void> = Promise.resolve();
    // The last app known to be on the panel
    private shown: string | null = null;
    private loads = inOrder();

    async load(): Promise<void> {
        const request = this.latest;
        const askedAt = Date.now();
        const response = await busyStore.run(() => this.loads(apiRequest<AppsState>(ENDPOINTS.APPS)));
        if (!response) return;
        const switched = request !== this.latest;
        if (response.data) {
            const { apps } = response.data;
            for (const app of apps) {
                // Another app by the same name must not get what was typed for this one
                const before = this.state?.apps.find(({ id }) => id === app.id);
                if (before && before.package?.source !== app.package?.source) dropAppForm(app.id);
                appForm(app.id).sync(app.config, askedAt);
            }
            keepAppForms(apps.map(app => app.id));
            const active = switched && this.state ? this.state.active : response.data.active;
            this.state = { apps, active };
        }
        // A switch made meanwhile tells how that went itself
        if (switched) return;
        if (response.data) this.shown = response.data.active;
        this.failure = requestFailure(response, "Couldn't load the apps");
        this.stale = !response.data;
    }

    // Optimistic: the UI switches at once, then follows the board if that fails
    async activate(app: AppInfo): Promise<void> {
        if (!this.state) return;
        const request = ++this.latest;
        this.state.active = app.id;
        this.failure = null;
        const previous = this.switching;
        await (this.switching = busyStore.run(async () => {
            await previous;
            if (request !== this.latest) return;
            const change = await apiRequest<null>(ENDPOINTS.APP_ACTIVE, "POST", {id: app.id});
            if (wasApplied(change)) this.shown = app.id;
            if (request !== this.latest) return;
            if (change.error === null) {
                this.latest++;
                // A list loaded meanwhile may have shown the previous one
                this.state!.active = app.id;
                // It was started again, which may have worked
                if (app.package?.problem) await this.load();
                return;
            }

            const current = await this.loads(apiRequest<AppsState>(ENDPOINTS.APPS));
            if (request !== this.latest) return;
            this.latest++;
            // Without an answer of its own, a newer one came in first. It's shown already, unless it failed too
            const newer = { data: this.stale ? null : this.state, error: null };
            const settled = settleSwitch(change, app, this.shown, current ?? newer);
            this.state!.active = this.shown = settled.active;
            this.failure = settled.failure;
            if (current) this.stale = !current.data;
        }));
    }

    // A failed switch is only told once. What couldn't be loaded is still missing
    seenFailure(): void {
        if (!this.stale) this.failure = null;
    }
}

export const appsStore = new AppsStore();
