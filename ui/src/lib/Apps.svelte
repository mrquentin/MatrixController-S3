<script lang="ts">
    import type {AppInfo, AppsState, ConfigState} from "$lib/interfaces";
    import {apiRequest} from "$lib/api";
    import {requestFailure, settleSwitch, wasApplied, type Failure} from "$lib/failures";
    import {inOrder} from "$lib/order";
    import {busyStore} from "$lib/services/busy.svelte";
    import {appForm} from "$lib/services/form.svelte";
    import {restartStore} from "$lib/services/restart.svelte";
    import {ENDPOINTS} from "$lib/config";
    import {untrack} from "svelte";
    import {push} from "$lib/motion";
    import Alert from "$lib/Alert.svelte";
    import PageHeader from "$lib/PageHeader.svelte";
    import PanelPreview from "$lib/PanelPreview.svelte";
    import AppDetail from "$lib/AppDetail.svelte";
    import Icon, {type IconName} from "$lib/Icon.svelte";

    let { config }: { config: ConfigState | null } = $props();

    // Known apps get their own glyph and tint; new firmware apps fall back to a generic tile
    const APP_STYLE: Record<string, { icon: IconName, tint: string }> = {
        clock: { icon: 'clock', tint: 'bg-[#ff9500]' },
        text: { icon: 'text', tint: 'bg-[#007aff]' },
        weather: { icon: 'cloud', tint: 'bg-[#32ade6]' },
        f1: { icon: 'flag', tint: 'bg-[#ff3b30]' },
    };
    const FALLBACK_STYLE = { icon: 'overview' as IconName, tint: 'bg-[#8e8e93]' };

    let apps = $state<AppsState | null>(null);
    let failure = $state<Failure | null>(null);
    // The board's state couldn't be read, so what's shown may be out of date
    let stale = $state(false);
    let shownFailure = $derived(stale && restartStore.away ? null : failure);
    let openId = $state<string | null>(null);

    let activeApp = $derived(apps?.apps.find(a => a.id === apps?.active));
    let openApp = $derived(apps?.apps.find(a => a.id === openId));

    // Counts when a switch starts and when it's through. Only the latest one decides what's shown as active
    let latest = 0;
    // Switches are sent one after another, or the board could end up with the wrong one
    let switching: Promise<void> = Promise.resolve();
    // The last app known to be on the panel
    let shown: string | null = null;

    const loads = inOrder();

    async function load() {
        const request = latest;
        const askedAt = Date.now();
        const response = await busyStore.run(() => loads(apiRequest<AppsState>(ENDPOINTS.APPS)));
        if (!response) return;
        const switched = request !== latest;
        if (response.data) {
            const active = switched && apps ? apps.active : response.data.active;
            apps = { ...response.data, active };
            for (const app of apps.apps) appForm(app.id).sync(app.config, askedAt);
        }
        // A switch made meanwhile tells how that went itself
        if (switched) return;
        shown = apps?.active ?? null;
        failure = requestFailure(response, "Couldn't load the apps");
        stale = !response.data;
    }

    // Optimistic: the UI switches at once, then follows the board if that fails
    async function activate(app: AppInfo) {
        if (!apps) return;
        const request = ++latest;
        apps.active = app.id;
        failure = null;
        const previous = switching;
        await (switching = busyStore.run(async () => {
            await previous;
            if (request !== latest) return;
            const change = await apiRequest<null>(ENDPOINTS.APP_ACTIVE, "POST", {id: app.id});
            if (wasApplied(change)) shown = app.id;
            if (request !== latest) return;
            if (change.error === null) {
                latest++;
                // A list loaded meanwhile may have shown the previous one
                apps!.active = app.id;
                return;
            }

            const current = await loads(apiRequest<AppsState>(ENDPOINTS.APPS));
            if (request !== latest) return;
            latest++;
            // Without an answer of its own, a newer list is shown already
            const settled = settleSwitch(change, app, shown, current ?? { data: apps, error: null });
            apps!.active = shown = settled.active;
            failure = settled.failure;
            stale = current?.data === null;
        }));
    }

    function open(id: string | null) {
        openId = id;
        if (!stale) failure = null;
        window.scrollTo({ top: 0 });
    }

    // At first, and again after every restart
    $effect(() => {
        restartStore.returns;
        untrack(load);
    });
</script>

{#if openApp}
    <div in:push={{ direction: 1 }}>
        {#key openApp.id}
            <AppDetail app={openApp} active={apps?.active === openApp.id} failure={shownFailure} onRetry={stale ? load : undefined}
                       onActivate={() => activate(openApp)} onBack={() => open(null)}/>
        {/key}
    </div>
{:else}
    <div in:push={{ direction: -1 }}>
        <PageHeader title="Apps"/>

        {#if shownFailure}
            <div class="mb-6"><Alert {...shownFailure} onAction={stale ? load : undefined}/></div>
        {/if}

        {#if config}
            <div class="mb-8">
                <PanelPreview {config} label="Now showing" title={activeApp?.name ?? 'Nothing'}/>
            </div>
        {/if}

        {#if apps}
            <section>
                <h2 class="section-header">Library</h2>
                <ul class="grouped">
                    {#each apps.apps as app (app.id)}
                        {@const style = APP_STYLE[app.id] ?? FALLBACK_STYLE}
                        {@const isActive = apps.active === app.id}
                        {@const form = appForm(app.id)}
                        <li class="grouped-row gap-0 p-0">
                            <button type="button" class="pressable-row flex min-w-0 flex-1 items-center gap-3 py-2.5 pl-4 text-left transition-colors"
                                    onclick={() => open(app.id)}>
                                <span class="flex size-8 shrink-0 items-center justify-center rounded-[0.5rem] text-white {style.tint}">
                                    <Icon name={style.icon} class="size-5" strokeWidth={2}/>
                                </span>
                                <span class="min-w-0">
                                    <span class="block truncate">{app.name}</span>
                                    <span class="block text-[0.8125rem] {form.dirty || form.failure ? 'text-warning' : isActive ? 'text-success' : 'text-base-content/50'}">
                                        {form.dirty || form.failure ? 'Changes not saved' : isActive ? 'On the panel' : app.schema.length === 0 ? 'No settings' : `${app.schema.length} settings`}
                                    </span>
                                </span>
                                <Icon name="chevron" class="ml-auto size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                            </button>
                            <span class="flex w-24 shrink-0 justify-end pr-4">
                                {#if isActive}
                                    <span class="flex h-7 items-center gap-1 text-[0.8125rem] font-semibold text-success">
                                        <Icon name="check" class="size-4" strokeWidth={2.5}/> Showing
                                    </span>
                                {:else}
                                    <button type="button" class="pressable h-7 rounded-full bg-primary/12 px-3.5 text-[0.8125rem] font-semibold text-primary"
                                            onclick={() => activate(app)} aria-label="Show {app.name} on the panel">
                                        Show
                                    </button>
                                {/if}
                            </span>
                        </li>
                    {/each}
                </ul>
                <p class="section-footer">Only one app is on the panel at a time. Tap an app to change its settings.</p>
            </section>
        {/if}
    </div>
{/if}
