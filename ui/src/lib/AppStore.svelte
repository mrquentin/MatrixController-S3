<script lang="ts">
    import {onMount} from "svelte";
    import type {CatalogApp, CatalogRepository} from "$lib/interfaces";
    import {appsStore} from "$lib/services/apps.svelte";
    import {catalogStore, isNewer} from "$lib/services/catalog.svelte";
    import {formatBytes} from "$lib/format";
    import {describePermissions} from "$lib/permissions";
    import Alert from "$lib/Alert.svelte";
    import AppIcon from "$lib/AppIcon.svelte";
    import BackButton from "$lib/BackButton.svelte";
    import Icon from "$lib/Icon.svelte";
    import PageHeader from "$lib/PageHeader.svelte";
    import PasswordDialog, {type Change} from "$lib/PasswordDialog.svelte";

    // The apps in the repositories, to install and update
    let { onBack }: { onBack: () => void } = $props();

    let change = $state<Change | null>(null);
    let repositoryName = $state('');
    let fileInput = $state<HTMLInputElement>();

    let catalog = $derived(catalogStore.state);
    let installed = $derived(new Map(appsStore.state?.apps.map(app => [app.id, app])));

    onMount(() => { catalogStore.open(); });

    // What the button of an app does, null if there's nothing to do
    function action(repository: CatalogRepository, app: CatalogApp): 'Get' | 'Update' | 'Replace' | null {
        const current = installed.get(app.id);
        if (!app.version || (current && !current.package)) return null;
        if (!current) return 'Get';
        if (current.package!.source !== repository.name) return 'Replace';
        return isNewer(app.version, current.package!.version) ? 'Update' : null;
    }

    function note(repository: CatalogRepository, app: CatalogApp): string {
        const current = installed.get(app.id);
        if (!app.version) return 'Needs newer firmware';
        if (current && !current.package) return 'Part of the firmware';
        if (current?.package?.source === repository.name) {
            return isNewer(app.version, current.package.version) ? `${current.package.version} → ${app.version}` : `Installed, ${current.package.version}`;
        }
        return `${app.version}, ${formatBytes(app.size ?? 0)}`;
    }

    function ask(repository: CatalogRepository, app: CatalogApp) {
        const what = action(repository, app);
        change = {
            title: what === 'Update' ? `Update ${app.name} to ${app.version}?` : `Install ${app.name}?`,
            message: what === 'Replace' ? `This replaces the ${app.name} from ${installed.get(app.id)!.package!.source || 'a file'} and its settings. The new one:`
                : repository.official ? 'This app:' : `From ${repository.name}. Only install apps from people you trust. This app:`,
            details: describePermissions(app.permissions),
            confirmLabel: what === 'Update' ? 'Update' : 'Install',
            run: () => catalogStore.install(repository.name, app),
        };
    }

    function askAdd(event: Event) {
        event.preventDefault();
        const name = repositoryName.trim();
        if (!name) return;
        change = {
            title: 'Add this repository?',
            message: `${name} can then offer apps here. Nothing is installed until you choose it.`,
            confirmLabel: 'Add',
            run: async () => {
                const problem = await catalogStore.addRepository(name);
                if (!problem) repositoryName = '';
                return problem;
            },
        };
    }

    function askForget(repository: CatalogRepository) {
        change = {
            title: `Remove ${repository.name}?`,
            message: 'Apps you installed from it stay, but no longer get updates.',
            confirmLabel: 'Remove',
            destructive: true,
            run: () => catalogStore.removeRepository(repository.name),
        };
    }

    function pickFile(event: Event) {
        const input = event.currentTarget as HTMLInputElement;
        const file = input.files?.[0];
        // So that the same file can be picked again
        input.value = '';
        if (!file) return;
        change = {
            title: `Install ${file.name}?`,
            message: 'Only install packages from people you trust. If the app is installed from somewhere else, this replaces it and deletes its settings.',
            confirmLabel: 'Install',
            run: () => catalogStore.upload(file),
        };
    }
</script>

<BackButton label="Apps" {onBack}/>

<PageHeader title="Get apps" subtitle={catalog?.busy && !catalog.installing ? 'Looking for apps...' : undefined}/>

<div class="grid gap-8">
    {#if catalogStore.failure}
        <Alert {...catalogStore.failure} onAction={() => catalogStore.open()}/>
    {/if}

    {#each catalog?.repositories ?? [] as repository (repository.name)}
        <section>
            <h2 class="section-header">{repository.official ? 'Official apps' : repository.name}</h2>
            <ul class="grouped">
                {#each repository.apps as app (app.id)}
                    {@const what = action(repository, app)}
                    <li class="grouped-row gap-3">
                        <AppIcon icon={app.icon} tint={app.tint}/>
                        <span class="min-w-0">
                            <span class="block truncate">{app.name}</span>
                            <span class="block text-[0.8125rem] text-base-content/70">{app.description}</span>
                            <span class="block text-[0.8125rem] text-base-content/50">{note(repository, app)}</span>
                        </span>
                        {#if what}
                            <button type="button" class="pressable ml-auto h-7 shrink-0 rounded-full bg-primary/12 px-3.5 text-[0.8125rem] font-semibold text-primary disabled:opacity-40"
                                    disabled={catalog?.busy} onclick={() => ask(repository, app)} aria-label="{what} {app.name}">
                                {what}
                            </button>
                        {/if}
                    </li>
                {:else}
                    <li class="grouped-row text-base-content/55">
                        {repository.error ?? (repository.checkedSecondsAgo === undefined ? 'Not looked up yet' : 'No apps')}
                    </li>
                {/each}
                {#if !repository.official}
                    <li><button type="button" class="grouped-row pressable-row text-error" onclick={() => askForget(repository)}>Remove repository</button></li>
                {/if}
            </ul>
            {#if repository.error && repository.apps.length}
                <p class="section-footer text-error!">This list may be out of date: {repository.error}</p>
            {/if}
        </section>
    {/each}

    <div class="grouped">
        <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40" disabled={!catalog || catalog.busy}
                onclick={() => catalogStore.refresh()}>
            <Icon name="refresh" class="size-5" strokeWidth={2}/>
            Look for apps and updates
        </button>
    </div>

    <section>
        <h2 class="section-header">More places to get apps</h2>
        <form class="grouped" onsubmit={askAdd}>
            <label class="grouped-row cursor-text">
                <span class="shrink-0">Repository</span>
                <input bind:value={repositoryName} type="text" autocapitalize="off" autocomplete="off" spellcheck="false" placeholder="owner/name on GitHub"
                       class="min-w-0 flex-1 bg-transparent text-right outline-none"/>
            </label>
            <button type="submit" class="grouped-row pressable-row text-primary disabled:opacity-40" disabled={!repositoryName.trim() || catalog?.busy}>Add repository</button>
            <button type="button" class="grouped-row pressable-row text-primary" onclick={() => fileInput?.click()}>Install from a file</button>
        </form>
        <input bind:this={fileInput} type="file" accept=".tar,application/x-tar" class="hidden" onchange={pickFile}/>
        <p class="section-footer">Apps can only draw on the panel and reach the addresses they list. They can't see your WiFi password or other apps.</p>
    </section>
</div>

<PasswordDialog bind:change/>
