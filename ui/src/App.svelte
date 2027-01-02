<script lang="ts">
    import {onMount, untrack} from "svelte";
    import {fade} from "svelte/transition";
    import {prefersReducedMotion} from "svelte/motion";
    import {socketService} from "$lib/services/socket.svelte";
    import {ENDPOINTS} from "$lib/config";
    import {busyStore} from "$lib/services/busy.svelte";
    import {apiRequest, type ApiResponse} from "$lib/api";
    import {requestFailure, type Failure} from "$lib/failures";
    import {inOrder} from "$lib/order";
    import {firmwareStore} from "$lib/services/firmware.svelte";
    import {forms, settingsForm} from "$lib/services/form.svelte";
    import {navigation} from "$lib/services/navigation.svelte";
    import {restartStore} from "$lib/services/restart.svelte";
    import type {ConfigState, SystemConfig, SystemStatus} from "$lib/interfaces";
    import {FADE_MS} from "$lib/motion";
    import Alert from "$lib/Alert.svelte";
    import Icon, {type IconName} from "$lib/Icon.svelte";
    import Apps from "$lib/Apps.svelte";
    import Status from "$lib/Status.svelte";
    import Config from "$lib/Config.svelte";
    import Diagnostics from "$lib/Diagnostics.svelte";

    const TABS: { id: string, label: string, icon: IconName }[] = [
        { id: 'apps', label: 'Apps', icon: 'overview' },
        { id: 'status', label: 'Status', icon: 'status' },
        { id: 'config', label: 'Settings', icon: 'settings' },
    ];

    let config = $state<ConfigState | null>(null);
    let configFailure = $state<Failure | null>(null);
    let activeTab = $derived(navigation.tab);
    let scrolled = $state(false);

    onMount(() => {
        socketService.connect(ENDPOINTS.WEB_SOCKET);
    })

    // Before any page loads something again, or its forms would take the answer for one from before the
    // restart. The pages' own effects run ahead of this component's, but not of this kind
    $effect.pre(() => {
        if (restartStore.returns) untrack(() => forms.forEach(form => form.restarted()));
    });

    // At first, and again after every restart
    $effect(() => {
        restartStore.returns;
        untrack(() => { loadConfig(); });
    });

    const configLoads = inOrder();

    // Keeps the last settings that loaded if this fails. saved: what the board just accepted, which
    // then stands in for what it would have answered
    async function loadConfig(saved?: SystemConfig): Promise<ApiResponse<ConfigState>> {
        const askedAt = Date.now();
        const response = await busyStore.run(() => configLoads(apiRequest<ConfigState>(ENDPOINTS.SYSTEM_CONFIG)));
        // A newer one came in first. It's shown already, unless it failed
        if (!response) {
            if (configFailure && config && saved) config.config = saved;
            return { data: configFailure ? null : config, error: null };
        }
        if (response.data) {
            config = response.data;
            settingsForm.sync(config.config, askedAt);
        } else if (config && saved) config.config = saved;
        configFailure = requestFailure(response, "Couldn't load the settings");
        return response;
    }

    const checks = inOrder();

    // The connection also comes back after a restart this page didn't ask for, maybe into other firmware
    $effect(() => {
        restartStore.returns;
        if (socketService.isConnected) checkFirmware();
    });

    async function checkFirmware() {
        const response = await checks(apiRequest<SystemStatus>(ENDPOINTS.SYSTEM_STATUS));
        if (response?.data) firmwareStore.seen(response.data.firmwareVersion, response.data.uptimeSeconds);
    }
</script>

<svelte:window onscroll={() => scrolled = window.scrollY > 4}/>

<!-- Ongoing requests show here: they never block the page -->
{#snippet connection()}
    <span class="flex items-center gap-1.5 text-[0.8125rem] text-dim">
        {#if busyStore.active}
            <span class="spinner size-2.5!" role="status" aria-label="Loading"></span>
        {:else}
            <span class="mx-px size-2 rounded-full {socketService.isConnected ? 'bg-success' : 'bg-dim/50'}"></span>
        {/if}
        {socketService.isConnected ? 'Connected' : 'Offline'}
    </span>
{/snippet}

<div class="min-h-dvh lg:pl-54">

    <header class="sticky top-0 z-20 flex min-h-13 items-center justify-between border-b bg-base-200 px-4 pt-[env(safe-area-inset-top)] lg:hidden {scrolled ? 'border-line' : 'border-transparent'}">
        <span class="text-[1.0625rem] font-semibold">Matrix</span>
        {@render connection()}
    </header>

    <!-- Along the bottom on a phone, a sidebar on a computer -->
    <div class="fixed inset-x-0 bottom-0 z-20 border-t border-line bg-base-100 pb-[env(safe-area-inset-bottom)] lg:right-auto lg:top-0 lg:w-54 lg:border-t-0 lg:border-r lg:px-3">
        <div class="hidden px-3 pt-6 pb-5 lg:block">
            <p class="text-lg font-semibold">Matrix</p>
            {@render connection()}
        </div>
        <nav aria-label="Main">
            <ul class="mx-auto grid max-w-md grid-cols-3 lg:grid-cols-1 lg:gap-1">
                {#each TABS as tab}
                    {@const current = activeTab === tab.id}
                    <li>
                        <button type="button" aria-current={current ? 'page' : undefined}
                                class="flex w-full flex-col items-center gap-0.5 rounded-field pt-1.5 pb-2 text-xs font-medium lg:h-11 lg:flex-row lg:gap-3 lg:px-3 lg:py-0 lg:text-[0.9375rem] {current ? 'lg:bg-soft' : 'text-dim lg:hover:bg-fill/50'}"
                                onclick={() => navigation.openTab(tab.id)}>
                            <span class="rounded-field px-4.5 py-1 transition-colors lg:bg-transparent lg:p-0 {current ? 'bg-soft text-primary' : ''}">
                                <Icon name={tab.icon} class="size-5.5"/>
                            </span>
                            {tab.label}
                        </button>
                    </li>
                {/each}
            </ul>
        </nav>
    </div>

    <main class="mx-auto max-w-230 px-4 pt-1 pb-[calc(6rem+env(safe-area-inset-bottom))] lg:px-8 lg:py-7">
        <!-- Always there: screen readers only announce what changes inside -->
        <div role="status">
            {#if firmwareStore.changed}
                <div class="mb-4">
                    <Alert info title="The controller has new firmware" action="Reload" onAction={() => firmwareStore.reload()}
                           message="This page still belongs to the previous one. Reloading it drops changes you haven't saved in Settings or an app."/>
                </div>
            {/if}
            {#if restartStore.pending}
                <div class="mb-4">
                    {#if restartStore.phase === 'held'}
                        <Alert info title="Waiting to restart" message="The controller is finishing an update first. It restarts by itself after that."/>
                    {:else}
                        <Alert info {...restartStore.notice!}/>
                    {/if}
                </div>
            {/if}
        </div>

        {#if restartStore.phase === 'missing'}
            <div class="mb-4">
                <Alert title="The controller hasn't come back" onAction={() => restartStore.lookAgain()}
                       message="Check what the panel shows. If it's on another network or address now, reopen this page at {restartStore.notice?.address}."/>
            </div>
        {:else if restartStore.phase === 'unchanged'}
            <div class="mb-4">
                <Alert {...restartStore.notice?.failure ?? {
                    title: "The controller didn't restart",
                    message: 'It still runs as before. Try to restart it again in Settings.'
                }} action="Dismiss" onAction={() => restartStore.dismiss()}/>
            </div>
        {/if}

        {#key activeTab}
            <div in:fade={{ duration: prefersReducedMotion.current || navigation.animated ? 0 : FADE_MS }}>
                {#if activeTab === 'apps'}
                    <Apps {config}/>
                {:else}
                    <!-- Rows stay easy to follow from one end to the other -->
                    <div class="max-w-170">
                        {#if activeTab === 'status' && navigation.page === 'logs'}<Diagnostics onBack={() => navigation.close()}/>{:else if activeTab === 'status'}<Status/>{:else}<Config {config} failure={configFailure} reload={loadConfig}/>{/if}
                    </div>
                {/if}
            </div>
        {/key}
    </main>

</div>
