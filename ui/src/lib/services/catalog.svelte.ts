import {apiRequest, errorDetails, type ApiResponse} from "$lib/api";
import {ENDPOINTS, UPDATE_PASSWORD_HEADER} from "$lib/config";
import {requestFailure, type Failure} from "$lib/failures";
import type {AppInfo, Catalog, CatalogApp} from "$lib/interfaces";
import {appsStore} from "$lib/services/apps.svelte";
import {busyStore} from "$lib/services/busy.svelte";

const POLL_MS = 1000;
// The apps are looked up again after this long: when the page to get some is opened, and for the updates that
// the Apps page tells of
const RECHECK_AFTER_SECONDS = 10 * 60;
// What the board answers when there is no update password yet, see src/web/Authorize.cpp
const NO_PASSWORD = 'Set an update password first';
const RECHECK_UPDATES_AFTER_SECONDS = 24 * 60 * 60;

// Whether version a comes after b, both like 1.2.3
export function isNewer(a: string, b: string): boolean {
    const [left, right] = [a, b].map(version => version.split('.').map(Number));
    for (let i = 0; i < 3; i++) {
        if (left[i] !== right[i]) return left[i] > right[i];
    }
    return false;
}

// The apps there are to install, and installing them. The board does the work, this follows it
class CatalogStore {
    state = $state<Catalog | null>(null);
    failure = $state<Failure | null>(null);
    // Kept while the page is open once the board took it, so that it's only asked for once
    password = $state('');
    // The one being tried
    private trying = '';

    private following: Promise<void> | null = null;

    open = () => this.look(RECHECK_AFTER_SECONDS);
    // Without telling when it fails: nobody asked for it
    async lookForUpdates(): Promise<void> {
        await this.look(RECHECK_UPDATES_AFTER_SECONDS);
        this.failure = null;
    }

    private async look(maxAgeSeconds: number): Promise<void> {
        await this.load();
        const stale = this.state?.repositories.some(({ checkedSecondsAgo, error }) =>
            error || checkedSecondsAgo === undefined || checkedSecondsAgo > maxAgeSeconds);
        if (stale && !this.state?.busy) await this.refresh();
        else await this.follow();
    }

    async load(): Promise<void> {
        const response = await apiRequest<Catalog>(ENDPOINTS.APP_CATALOG);
        if (Array.isArray(response.data?.repositories)) this.state = response.data;
        this.failure = requestFailure(response, "Couldn't load the list of apps");
    }

    async refresh(): Promise<void> {
        const response = await busyStore.run(() => apiRequest<null>(ENDPOINTS.CATALOG_REFRESH, 'POST'));
        this.failure = requestFailure(response, "Couldn't look for apps");
        if (!this.failure) await this.follow();
    }

    // Until the board is done with what it's doing
    private follow(): Promise<void> {
        return this.following ??= (async () => {
            await this.load();
            while (this.state?.busy) {
                await new Promise(resolve => setTimeout(resolve, POLL_MS));
                await this.load();
            }
            this.following = null;
        })();
    }

    // These return why it didn't work, or null
    async install(repository: string, app: CatalogApp): Promise<string | null> {
        const problem = await this.change(ENDPOINTS.CATALOG_INSTALL, { repository, id: app.id, version: app.version, sha256: app.sha256, permissions: app.permissions });
        if (problem) return problem;
        // One from before this install would end too early
        await this.following;
        await this.follow();
        await appsStore.load();
        const error = this.state?.error ?? this.failure?.message;
        if (error) return error;
        // The controller may have restarted meanwhile, and then knows nothing of it
        const installed = appsStore.state?.apps.find(({ id }) => id === app.id)?.package;
        return installed?.version === app.version && installed?.source === repository ? null : "It wasn't installed, try again";
    }

    async addRepository(name: string): Promise<string | null> {
        const problem = await this.change(ENDPOINTS.REPOSITORY_ADD, { name });
        if (!problem) await this.refresh();
        return problem;
    }

    async removeRepository(name: string): Promise<string | null> {
        const problem = await this.change(ENDPOINTS.REPOSITORY_REMOVE, { name });
        await this.load();
        return problem;
    }

    async remove(id: string, settings: boolean): Promise<string | null> {
        const problem = await this.change(ENDPOINTS.APP_REMOVE, { id, settings });
        await appsStore.load();
        return problem;
    }

    async rollBack(id: string): Promise<string | null> {
        const problem = await this.change(ENDPOINTS.APP_ROLLBACK, { id });
        await appsStore.load();
        return problem;
    }

    async upload(file: File): Promise<string | null> {
        const problem = await busyStore.run(async () => {
            try {
                const response = await fetch(ENDPOINTS.APP_UPLOAD, {
                    method: 'POST', body: file,
                    headers: { 'Content-Type': 'application/octet-stream', [UPDATE_PASSWORD_HEADER]: this.trying || this.password },
                });
                const error = response.ok ? null : errorDetails(await response.text(), response.status);
                this.settlePassword(response.status, error);
                return error;
            } catch {
                return 'The upload was interrupted';
            }
        });
        await appsStore.load();
        return problem;
    }

    // The app in the repository it came from, if there's a newer version
    updateFor(app: AppInfo): CatalogApp | undefined {
        if (!app.package?.source) return undefined;
        const repository = this.state?.repositories.find(({ name }) => name === app.package!.source);
        return repository?.apps.find(({ id, version }) => id === app.id && version && isNewer(version, app.package!.version));
    }

    // Asks before a long upload, which the board would otherwise only refuse at the end
    verifyPassword = () => this.change(ENDPOINTS.UPDATE_VERIFY);
    installFirmware = () => this.change(ENDPOINTS.RELEASE_INSTALL);

    private async change(url: string, body?: object): Promise<string | null> {
        const response: ApiResponse<null> = await busyStore.run(() =>
            apiRequest<null>(url, 'POST', body, { [UPDATE_PASSWORD_HEADER]: this.trying || this.password }));
        this.settlePassword(response.error === null ? 200 : response.status, response.error);
        return response.error;
    }

    // Uses this password for the next change, and keeps it if the board takes it
    tryPassword(password: string): void {
        this.trying = password;
    }

    private settlePassword(status: number | undefined, error: string | null): void {
        const { trying } = this;
        this.trying = '';
        // The board checks it before anything else, so it's right if something else is wrong. Unless none is set
        if (status !== undefined && (status < 300 || (status === 409 && error !== NO_PASSWORD))) this.password = trying || this.password;
        // Asked for again next time
        else if (status === 401) this.password = '';
    }
}

export const catalogStore = new CatalogStore();
