<script lang="ts">
    import type {ConfigState} from "$lib/interfaces";
    import {appsStore} from "$lib/services/apps.svelte";
    import {appForm, rotationForm} from "$lib/services/form.svelte";
    import {restartStore} from "$lib/services/restart.svelte";
    import {untrack} from "svelte";
    import {push} from "$lib/motion";
    import Alert from "$lib/Alert.svelte";
    import PageHeader from "$lib/PageHeader.svelte";
    import PanelPreview from "$lib/PanelPreview.svelte";
    import AppDetail from "$lib/AppDetail.svelte";
    import AppIcon from "$lib/AppIcon.svelte";
    import RotationPage from "$lib/RotationPage.svelte";
    import AppStore from "$lib/AppStore.svelte";
    import Icon from "$lib/Icon.svelte";
    import {catalogStore} from "$lib/services/catalog.svelte";

    let { config }: { config: ConfigState | null } = $props();

    let apps = $derived(appsStore.state);
    let shownFailure = $derived(appsStore.stale && restartStore.away ? null : appsStore.failure);
    let retry = $derived(appsStore.stale ? () => appsStore.load() : undefined);
    let openId = $state<string | null>(null);
    let storeOpen = $state(false);
    let rotationOpen = $state(false);

    let activeApp = $derived(apps?.apps.find(a => a.id === apps?.active));
    let openApp = $derived(apps?.apps.find(a => a.id === openId));

    function open(id: string | null) {
        openId = id;
        appsStore.seenFailure();
        window.scrollTo({ top: 0 });
    }

    function openStore(open: boolean) {
        storeOpen = open;
        window.scrollTo({ top: 0 });
    }

    function openRotation(open: boolean) {
        rotationOpen = open;
        appsStore.seenFailure();
        window.scrollTo({ top: 0 });
    }

    let rotating = $derived(!!apps?.rotation.enabled);
    let rotationNames = $derived(apps?.rotation.apps.map(turn => apps?.apps.find(({ id }) => id === turn.id)?.name ?? turn.id).join(', '));

    // The app on the panel changes by itself now
    const FOLLOW_MS = 2000;
    $effect(() => {
        if (!rotating) return;
        const timer = setInterval(() => { if (!document.hidden && !restartStore.away) appsStore.follow(); }, FOLLOW_MS);
        return () => clearInterval(timer);
    });

    // At first, and again after every restart
    $effect(() => {
        restartStore.returns;
        untrack(() => appsStore.load());
    });

    // Once the settings are in, which the simulator never has: it can't look for apps
    let lookedForUpdates = false;
    $effect(() => {
        if (!config || lookedForUpdates) return;
        lookedForUpdates = true;
        untrack(() => catalogStore.lookForUpdates());
    });
</script>

{#if openApp}
    <div in:push={{ direction: 1 }}>
        {#key `${openApp.id} ${openApp.package?.source}`}
            <AppDetail app={openApp} active={apps?.active === openApp.id} failure={shownFailure} onRetry={retry}
                       onActivate={() => appsStore.activate(openApp)} onBack={() => open(null)} manage={!!config}/>
        {/key}
    </div>
{:else if storeOpen}
    <div in:push={{ direction: 1 }}>
        <AppStore onBack={() => openStore(false)}/>
    </div>
{:else if rotationOpen && apps}
    <div in:push={{ direction: 1 }}>
        <RotationPage {apps} failure={shownFailure} onRetry={retry} onBack={() => openRotation(false)}/>
    </div>
{:else}
    <div in:push={{ direction: -1 }}>
        <PageHeader title="Apps"/>

        {#if shownFailure}
            <div class="mb-6"><Alert {...shownFailure} onAction={retry}/></div>
        {/if}

        {#if config}
            <div class="mb-8">
                <PanelPreview {config} label="Now showing" title={activeApp?.name ?? 'Nothing'}/>
            </div>
        {/if}

        {#if apps}
            <section class="mb-8">
                <h2 class="section-header">Rotation</h2>
                <div class="grouped">
                    <div class="grouped-row gap-0 p-0">
                        <button type="button" class="pressable-row flex min-w-0 flex-1 items-center gap-3 py-2.5 pl-4 text-left transition-colors"
                                onclick={() => openRotation(true)}>
                            <AppIcon icon="rotation" tint="#5856d6"/>
                            <span class="min-w-0">
                                <span class="block truncate">Rotate apps</span>
                                <span class="block truncate text-[0.8125rem] {rotationForm.dirty || rotationForm.failure ? 'text-warning' : rotating ? 'text-success' : 'text-base-content/50'}">
                                    {rotationForm.dirty || rotationForm.retry ? 'Changes not saved' : rotationForm.failure ? 'Last change was lost' : rotationNames || 'Choose apps that take turns'}
                                </span>
                            </span>
                            <Icon name="chevron" class="ml-auto size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                        </button>
                        <span class="flex w-24 shrink-0 justify-end pr-4">
                            {#if rotating || apps.rotation.apps.length > 1}
                                <button type="button" class="pressable h-7 rounded-full bg-primary/12 px-3.5 text-[0.8125rem] font-semibold text-primary"
                                        onclick={() => appsStore.rotate(!rotating)} aria-label="{rotating ? 'Stop' : 'Start'} the rotation">
                                    {rotating ? 'Stop' : 'Start'}
                                </button>
                            {/if}
                        </span>
                    </div>
                </div>
            </section>
            <section>
                <h2 class="section-header">Library</h2>
                <ul class="grouped">
                    {#each apps.apps as app (app.id)}
                        {@const isActive = apps.active === app.id}
                        {@const form = appForm(app.id)}
                        <li class="grouped-row gap-0 p-0">
                            <button type="button" class="pressable-row flex min-w-0 flex-1 items-center gap-3 py-2.5 pl-4 text-left transition-colors"
                                    onclick={() => open(app.id)}>
                                <AppIcon icon={app.package?.icon ?? 'clock'} tint={app.package?.tint ?? '#ff9500'}/>
                                <span class="min-w-0">
                                    <span class="block truncate">{app.name}</span>
                                    <span class="block text-[0.8125rem] {form.dirty || form.failure || app.package?.problem ? 'text-warning' : isActive ? 'text-success' : 'text-base-content/50'}">
                                        {form.dirty || form.retry ? 'Changes not saved' : form.failure ? 'Last change was lost' : app.package?.problem ? 'Has stopped' : catalogStore.updateFor(app) ? 'Update available' : isActive ? 'On the panel' : app.schema.length === 0 ? 'No settings' : `${app.schema.length} settings`}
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
                                            onclick={() => appsStore.activate(app)} aria-label="Show {app.name} on the panel">
                                        Show
                                    </button>
                                {/if}
                            </span>
                        </li>
                    {/each}
                </ul>
                <p class="section-footer">{rotating ? 'The apps in the rotation take turns. Showing one yourself stops the rotation.' : 'Only one app is on the panel at a time.'} Tap an app to change its settings.</p>
            </section>
            <!-- Not in the simulator, which has no internet to get apps from -->
            {#if config}
                <div class="grouped mt-8">
                    <button type="button" class="grouped-row pressable-row font-medium text-primary transition-colors" onclick={() => openStore(true)}>
                        <Icon name="download" class="size-5" strokeWidth={2}/>
                        Get apps
                        <Icon name="chevron" class="ml-auto size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                </div>
            {/if}
        {/if}
    </div>
{/if}
