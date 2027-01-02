<script lang="ts">
    import type {AppsState, ConfigState} from "$lib/interfaces";
    import {appsStore} from "$lib/services/apps.svelte";
    import {appForm, rotationForm} from "$lib/services/form.svelte";
    import {restartStore} from "$lib/services/restart.svelte";
    import {untrack} from "svelte";
    import {MediaQuery} from "svelte/reactivity";
    import {push} from "$lib/motion";
    import Alert from "$lib/Alert.svelte";
    import PanelMirror from "$lib/PanelMirror.svelte";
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
    let live = $state(false);
    let problem = $state('');

    // Tailwind's lg: there, the rotation fits beside the picture
    const wide = new MediaQuery('(min-width: 64rem)');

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
    <div in:push={{ direction: -1 }} class="grid gap-4">
        <h1 class="sr-only">Apps</h1>

        {#if shownFailure}<Alert {...shownFailure} onAction={retry}/>{/if}

        {#if config}
            <section class="grouped grid gap-3 p-3.5 lg:grid-cols-[1fr_14.5rem] lg:gap-6 lg:p-5">
                <PanelMirror bind:live bind:problem/>
                <div class="flex flex-wrap items-center gap-3 lg:flex-col lg:flex-nowrap lg:items-stretch lg:gap-4">
                    <div class="min-w-0 flex-1 lg:flex-none">
                        <h2 class="truncate text-xl font-semibold lg:text-2xl">{activeApp?.name ?? 'Nothing'}</h2>
                        <p class="note" role="status">{live ? 'On the panel now' : problem ? `${problem}. Trying again…` : 'Waiting for a picture…'}</p>
                    </div>
                    {#if activeApp}
                        <button type="button" class="btn" onclick={() => open(activeApp.id)}>App settings</button>
                    {/if}
                    {#if wide.current && apps}
                        <div class="mt-auto border-t border-line pt-4">{@render rotation(apps)}</div>
                    {/if}
                </div>
            </section>
        {/if}

        {#if apps}
            <h2 class="sr-only">Library</h2>
            <ul class="grid grid-cols-[repeat(auto-fill,minmax(max(8.5rem,30%),1fr))] gap-2.5">
                {#each apps.apps as app (app.id)}
                    {@const isActive = apps.active === app.id}
                    {@const form = appForm(app.id)}
                    {@const warns = form.dirty || form.failure || app.package?.problem}
                    <li class="relative">
                        <!-- The one on the panel has nothing left to show, so it opens as well -->
                        <button type="button" class="tile {isActive ? 'border-primary bg-soft' : 'border-line bg-base-100'}"
                                aria-label={isActive ? `${app.name}, on the panel` : `Show ${app.name} on the panel`}
                                onclick={() => isActive ? open(app.id) : appsStore.activate(app)}>
                            <span class={isActive ? 'text-primary' : 'text-dim'}><AppIcon icon={app.package?.icon}/></span>
                            <span class="mt-3 block w-full truncate font-semibold">{app.name}</span>
                            <span class="note {warns ? 'text-warning' : isActive ? 'text-primary' : ''}">
                                {form.dirty || form.retry ? 'Changes not saved' : form.failure ? 'Last change was lost' : app.package?.problem ? 'Has stopped' : catalogStore.updateFor(app) ? 'Update available' : isActive ? 'Showing' : 'Tap to show'}
                            </span>
                        </button>
                        <button type="button" class="absolute top-1 right-1 grid size-11 place-items-center rounded-field text-dim hover:text-base-content"
                                aria-label="{app.name} settings" onclick={() => open(app.id)}>
                            <Icon name="settings" class="size-5"/>
                        </button>
                    </li>
                {/each}
                <!-- Not in the simulator, which has no internet to get apps from -->
                {#if config}
                    <li>
                        <button type="button" class="tile border-line bg-base-100" onclick={() => openStore(true)}>
                            <span class="text-dim"><Icon name="plus"/></span>
                            <span class="mt-3 block font-semibold">Get apps</span>
                            <span class="note">Browse the catalog</span>
                        </button>
                    </li>
                {/if}
            </ul>

            {#if !wide.current || !config}
                <section class="grouped px-4 py-3">{@render rotation(apps)}</section>
            {/if}
        {/if}
    </div>
{/if}

{#snippet rotation({ rotation: { apps: turns } }: AppsState)}
    <div class="flex flex-wrap items-center gap-3">
        <div class="min-w-0 flex-1">
            <h2 class="font-semibold">Rotation</h2>
            <p class="note {rotationForm.dirty || rotationForm.failure ? 'text-warning' : rotating ? 'text-primary' : ''}">
                {rotationForm.dirty || rotationForm.retry ? 'Changes not saved' : rotationForm.failure ? 'Last change was lost' : rotationNames || 'Apps can take turns on the panel'}
            </p>
        </div>
        <div class="flex gap-2">
            <button type="button" class="btn" aria-label="Edit the rotation" onclick={() => openRotation(true)}>{turns.length ? 'Edit' : 'Set up'}</button>
            {#if rotating || turns.length > 1}
                <button type="button" class="btn" onclick={() => appsStore.rotate(!rotating)} aria-label="{rotating ? 'Stop' : 'Start'} the rotation">
                    {rotating ? 'Stop' : 'Start'}
                </button>
            {/if}
        </div>
    </div>
{/snippet}

<style>
    .tile {
        display: flex;
        flex-direction: column;
        align-items: flex-start;
        width: 100%;
        height: 100%;
        padding: 0.875rem;
        text-align: left;
        border-width: 1px;
        border-radius: var(--radius-box);
        transition: border-color 150ms ease;
    }
    @media (hover: hover) {
        .tile:hover {
            border-color: var(--color-dim);
        }
    }
</style>
