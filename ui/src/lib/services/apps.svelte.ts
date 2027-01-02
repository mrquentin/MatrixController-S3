import {apiRequest} from "$lib/api";
import {ENDPOINTS} from "$lib/config";
import {requestFailure, settleSwitch, wasApplied, type Failure} from "$lib/failures";
import type {ActiveApp, AppInfo, AppRotation, AppsState} from "$lib/interfaces";
import {inOrder} from "$lib/order";
import {busyStore} from "$lib/services/busy.svelte";
import {appForm, dropAppForm, keepAppForms, rotationForm} from "$lib/services/form.svelte";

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
            const { apps, rotation } = response.data;
            for (const app of apps) {
                // Another app by the same name must not get what was typed for this one
                const before = this.state?.apps.find(({ id }) => id === app.id);
                if (before && before.package?.source !== app.package?.source) dropAppForm(app.id);
                appForm(app.id).sync(app.config, askedAt);
            }
            keepAppForms(apps.map(app => app.id));
            rotationForm.sync({ apps: rotation.apps }, askedAt);
            let { active } = response.data;
            if (switched && this.state) {
                active = this.state.active;
                rotation.enabled = this.state.rotation.enabled;
            }
            this.state = { apps, active, rotation };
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
        // It stays on the panel from now on
        this.state.rotation.enabled = false;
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
            if (current?.data) this.state!.rotation = current.data.rotation;
            this.failure = settled.failure;
            if (current) this.stale = !current.data;
        }));
    }

    // Starts or stops the rotation. Waits its turn like a switch to another app, which it is one of
    async rotate(enabled: boolean): Promise<void> {
        if (!this.state) return;
        const request = ++this.latest;
        this.state.rotation.enabled = enabled;
        this.failure = null;
        const previous = this.switching;
        await (this.switching = busyStore.run(async () => {
            await previous;
            if (request !== this.latest) return;
            const change = await apiRequest<AppRotation>(ENDPOINTS.APP_ROTATION, "POST", { enabled });
            if (request !== this.latest) return;
            const done = ++this.latest;
            await this.load();
            if (change.error === null || done !== this.latest || this.failure) return;
            this.failure = {
                title: wasApplied(change) ? "The change wasn't saved" : `Couldn't ${enabled ? 'start' : 'stop'} the rotation`,
                message: change.error,
            };
        }));
    }

    private following = false;

    // Finds out which app's turn it is. Quietly: the next time may work
    async follow(): Promise<void> {
        if (!this.state || this.following) return;
        const request = this.latest;
        this.following = true;
        const { data } = await apiRequest<ActiveApp>(ENDPOINTS.APP_ACTIVE);
        this.following = false;
        // Not over a switch made meanwhile
        if (!data || request !== this.latest) return;
        this.state.active = this.shown = data.active;
        this.state.rotation.enabled = data.rotating;
    }

    // A failed switch is only told once. What couldn't be loaded is still missing
    seenFailure(): void {
        if (!this.stale) this.failure = null;
    }
}

export const appsStore = new AppsStore();
