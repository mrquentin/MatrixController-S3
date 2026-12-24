<script module lang="ts">
    import {inOrder} from "$lib/order";

    // Shared by every time this page is opened: a late answer from an earlier one is old
    const wifiLoads = inOrder();
    const updateLoads = inOrder();
</script>

<script lang="ts">
    import {onMount} from "svelte";
    import {apiRequest, type ApiResponse} from "$lib/api";
    import {requestFailure, type Failure} from "$lib/failures";
    import type {ConfigState, OrientationMode, SystemConfig, UpdateStatus, WifiState} from "$lib/interfaces";
    import Alert from "$lib/Alert.svelte";
    import {busyStore} from "$lib/services/busy.svelte";
    import {firmwareStore} from "$lib/services/firmware.svelte";
    import {settingsForm as form} from "$lib/services/form.svelte";
    import {restartStore, type Moment} from "$lib/services/restart.svelte";
    import {themeStore, type ThemeMode} from "$lib/services/theme.svelte";
    import {ENDPOINTS, ORIENTATION_LABELS, TIMEZONES} from "$lib/config";
    import PageHeader from "$lib/PageHeader.svelte";
    import SegmentedControl from "$lib/SegmentedControl.svelte";
    import SaveBar from "$lib/SaveBar.svelte";
    import Icon from "$lib/Icon.svelte";
    import ConfirmDialog from "$lib/ConfirmDialog.svelte";
    import WifiPage from "$lib/WifiPage.svelte";
    import OptionsPage from "$lib/OptionsPage.svelte";
    import FirmwarePage from "$lib/FirmwarePage.svelte";
    import {push} from "$lib/motion";
    import {splitLabel} from "$lib/format";

    let { config, failure, reload }: {
        config: ConfigState | null,
        // Why the settings couldn't be loaded
        failure: Failure | null,
        // saved: settings the board just applied
        reload: (saved?: SystemConfig) => Promise<ApiResponse<ConfigState>>
    } = $props();

    // WiFi and restart: each change restarts the controller, so each is confirmed first
    let wifi = $state<WifiState | null>(null);
    let wifiSsid = $derived(wifi?.ssid ?? null);
    let address = $derived(wifi ? `http://${wifi.hostname}` : 'its address');
    let wifiFailure = $state<Failure | null>(null);
    let loadFailure = $derived(failure ?? wifiFailure);
    // Pushed page shown instead of the settings list
    let subpage = $state<'wifi' | 'timezone' | 'firmware' | null>(null);
    let confirmForget = $state(false);
    let confirmRestart = $state(false);
    let actionFailure = $state<Failure | null>(null);

    async function loadWifi() {
        const response = await wifiLoads(apiRequest<WifiState>(ENDPOINTS.WIFI));
        if (!response) return;
        if (response.data) wifi = response.data;
        wifiFailure = requestFailure(response, "Couldn't load the WiFi settings");
    }

    let updateStatus = $state<UpdateStatus | null>(null);
    let updateFailure = $state<Failure | null>(null);
    // When updateStatus was asked for
    let updateAsked: Moment = { at: 0 };

    async function loadUpdate() {
        const asked = { at: Date.now(), uptime: firmwareStore.uptime };
        const response = await updateLoads(apiRequest<UpdateStatus>(ENDPOINTS.UPDATE));
        if (!response) return;
        if (response.data) {
            updateStatus = response.data;
            updateAsked = asked;
            firmwareStore.seen(response.data.version);
        }
        updateFailure = requestFailure(response, "Couldn't load the firmware details");
    }

    async function loadAll() {
        await busyStore.run(() => Promise.all([reload(), loadWifi(), loadUpdate()]));
    }

    // At first, and again after every restart
    $effect(() => {
        restartStore.returns;
        loadWifi();
        loadUpdate();
    });

    // Another browser may have changed the settings. App.svelte loads them again after a restart
    onMount(() => { reload(); });

    function show(page: typeof subpage) {
        subpage = page;
        actionFailure = null;
        window.scrollTo({ top: 0 });
    }

    // Asks the controller for something that ends in a restart. next: what to do meanwhile, failed: the title if
    // it refuses. address: see RestartNotice. Returns whether the controller took it, null if its answer got lost
    async function restartWith(url: string, body: object | undefined, title: string, next: string, failed: string,
                               address?: string): Promise<boolean | null> {
        actionFailure = null;
        // How the last one went no longer matters
        restartStore.dismiss();
        // The outcome shows at the top, the buttons are at the bottom. The WiFi page sees to that itself
        if (subpage !== 'wifi') window.scrollTo({ top: 0 });
        const asked = { at: Date.now() };
        const response = await busyStore.run(() => apiRequest<null>(url, "POST", body));
        if (response.error === null) {
            restartStore.expect({ title, message: `The controller is restarting. ${next}`, address }, asked);
            return true;
        }
        const failure = { title: failed, message: response.error };
        if (response.status) {
            actionFailure = failure;
            return false;
        }
        restartStore.expect({
            title: 'The controller may be restarting',
            message: `Its answer didn't arrive. ${next}`,
            address,
            failure
        }, asked);
        return null;
    }

    function joinWifi(ssid: string, password: string) {
        return restartWith(ENDPOINTS.WIFI, { ssid, password }, `Joining ${ssid}`,
            `If it ends up on another network or address, reopen this page at ${address}. If it can't join, the panel shows its setup network instead.`,
            `Couldn't join ${ssid}`, address);
    }

    function forgetWifi() {
        restartWith(ENDPOINTS.WIFI_FORGET, undefined, 'WiFi forgotten',
            'Once it is in setup mode, join the network shown on the panel to set up WiFi again.',
            "Couldn't forget the network");
    }

    // The board restarts by itself once an update is in. since: when this page started to upload it
    function updateInstalled(version: string | null, since: Moment = updateAsked) {
        restartStore.expect({
            title: version ? `Installing ${version}` : 'Update installed',
            message: 'The controller is restarting into the new firmware. This page picks it up again once it is back.',
            address
        }, since);
    }

    function restart() {
        restartWith(ENDPOINTS.RESTART, undefined, 'Restarting', 'This page picks it up again once it is back.',
            "The controller didn't restart", address);
    }

    let limits = $derived(config?.limits);

    let modifiedConfig = $derived(form.values);

    let brightnessPercent = $derived(modifiedConfig && limits
        ? Math.round(modifiedConfig.display.brightness / limits.maxBrightness * 100) : 0);

    const orientationOptions = (Object.keys(ORIENTATION_LABELS) as OrientationMode[])
        .map(mode => ({ value: mode, label: ORIENTATION_LABELS[mode] }));
    const themeOptions: { value: ThemeMode, label: string }[] = [
        { value: 'system', label: 'Automatic' },
        { value: 'light', label: 'Light' },
        { value: 'dark', label: 'Dark' },
    ];

    let theme = $state(themeStore.mode);
    $effect(() => themeStore.set(theme));

    let timezone = $derived(modifiedConfig?.timezone ?? '');
    // Keep a timezone set outside the UI selectable instead of silently replacing it
    let timezoneOptions = $derived(TIMEZONES.some(t => t.value === timezone)
        ? TIMEZONES : [...TIMEZONES, { label: timezone, value: timezone }]);
    // The row has little room: "Paris, Berlin, Rome (CET/CEST)" shows as "Paris, Berlin, Rome"
    let timezoneLabel = $derived(splitLabel(timezoneOptions.find(t => t.value === timezone)?.label ?? timezone).name);

    function save(): Promise<boolean> {
        return busyStore.run(() => form.save(
            settings => apiRequest<null>(ENDPOINTS.SYSTEM_CONFIG, "POST", settings),
            async (_change, applied) => {
                const response = await reload(applied);
                return { ...response, data: response.data?.config ?? null };
            }));
    }
</script>

{#if subpage === 'wifi'}
    <div in:push={{ direction: 1 }}>
        <WifiPage current={wifiSsid ?? ''} {address} onBack={() => show(null)} onJoin={joinWifi} failure={actionFailure}/>
    </div>
{:else if subpage === 'firmware'}
    <div in:push={{ direction: 1 }}>
        <FirmwarePage status={updateStatus} failure={updateFailure} reload={loadUpdate} onBack={() => show(null)} onInstalled={updateInstalled}/>
    </div>
{:else if subpage === 'timezone' && modifiedConfig}
    <div in:push={{ direction: 1 }}>
        <OptionsPage title="Time zone" backLabel="Settings" options={timezoneOptions}
                     bind:value={modifiedConfig.timezone} onBack={() => show(null)}
                     footer="Applies once you save the settings."/>
    </div>
{:else}
    <div in:push={{ direction: -1 }}>
        <PageHeader title="Settings"/>

        {#if actionFailure}
            <div class="mb-6"><Alert {...actionFailure}/></div>
        {:else if loadFailure && !restartStore.away}
            <div class="mb-6"><Alert {...loadFailure} onAction={loadAll}/></div>
        {/if}

        <div class="grid gap-8">

            {#if modifiedConfig && limits}
            <section>
                <h2 class="section-header">Panel</h2>
                <div class="grouped">
                    <div class="grouped-row flex-col items-stretch gap-2 py-3">
                        <div class="flex items-center">
                            <span>Brightness</span>
                            <span class="row-value">{brightnessPercent}%</span>
                        </div>
                        <input type="range" min="0" max={limits.maxBrightness} aria-label="Brightness"
                               bind:value={modifiedConfig.display.brightness} class="slider"
                               style="--fill: {brightnessPercent}%"/>
                    </div>
                    <div class="grouped-row">
                        <span class="shrink-0">Orientation</span>
                        <div class="ml-auto w-56">
                            <SegmentedControl label="Orientation" options={orientationOptions} bind:value={modifiedConfig.display.orientation}/>
                        </div>
                    </div>
                    <label class="grouped-row cursor-pointer">
                        <span>Double buffering</span>
                        <input type="checkbox" bind:checked={modifiedConfig.display.doubleBuffer} class="switch ml-auto"/>
                    </label>
                </div>
                <p class="section-footer">Auto turns the picture over when the panel is hung upside down, using the board's accelerometer. Brightness and orientation apply when you save. Double buffering takes effect after the controller restarts.</p>
            </section>

            <section>
                <h2 class="section-header">Time</h2>
                <div class="grouped">
                    <button type="button" class="grouped-row pressable-row" onclick={() => show('timezone')}>
                        <span class="shrink-0">Time zone</span>
                        <span class="row-value">{timezoneLabel}</span>
                        <Icon name="chevron" class="size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                </div>
                <p class="section-footer">Used by the Clock app. Daylight saving time is handled automatically.</p>
            </section>

            <section>
                <h2 class="section-header">Developer</h2>
                <div class="grouped">
                    <label class="grouped-row cursor-pointer">
                        <span>Debug logging</span>
                        <input type="checkbox" bind:checked={modifiedConfig.debug} class="switch ml-auto"/>
                    </label>
                </div>
            </section>

            <SaveBar {form} onSave={save}/>
            {/if}

            <section>
                <h2 class="section-header">Appearance</h2>
                <div class="grouped">
                    <div class="grouped-row">
                        <SegmentedControl label="Appearance" options={themeOptions} bind:value={theme}/>
                    </div>
                </div>
                <p class="section-footer">Stored in this browser only.</p>
            </section>

            <section>
                <h2 class="section-header">WiFi</h2>
                <div class="grouped">
                    <div class="grouped-row">
                        <span>Network</span>
                        <span class="row-value">{wifiSsid ?? '—'}</span>
                    </div>
                    <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40"
                            disabled={restartStore.pending} onclick={() => show('wifi')}>
                        <span>Change network</span>
                        <Icon name="chevron" class="ml-auto size-4 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                    <button type="button" class="grouped-row pressable-row text-error disabled:opacity-40"
                            disabled={restartStore.pending} onclick={() => confirmForget = true}>
                        Forget network
                    </button>
                </div>
                <p class="section-footer">Forgetting the network restarts the controller in setup mode, with its own WiFi network shown on the panel.</p>
            </section>

            <section>
                <h2 class="section-header">Device</h2>
                <div class="grouped">
                    <button type="button" class="grouped-row pressable-row disabled:opacity-40"
                            disabled={restartStore.pending} onclick={() => show('firmware')}>
                        <span class="shrink-0">Firmware</span>
                        <span class="row-value truncate">{updateStatus?.version ?? '—'}</span>
                        {#if updateStatus?.release?.updateAvailable}
                            <span class="badge badge-primary badge-sm shrink-0">Update available</span>
                        {/if}
                        {#if updateStatus?.rolledBack}<Icon name="warning" class="size-4 shrink-0 text-warning"/>{/if}
                        <Icon name="chevron" class="size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                    <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40"
                            disabled={restartStore.pending} onclick={() => confirmRestart = true}>
                        Restart controller
                    </button>
                </div>
            </section>

        </div>
    </div>
{/if}

<ConfirmDialog bind:open={confirmForget} title="Forget {wifiSsid || 'this network'}?" destructive
               message="The controller restarts in setup mode and leaves this network. You'll need to join its setup network to connect it again."
               confirmLabel="Forget" onConfirm={forgetWifi}/>

<ConfirmDialog bind:open={confirmRestart} title="Restart the controller?"
               message="It takes a few seconds, and the panel shows its start-up screens again."
               confirmLabel="Restart" onConfirm={restart}/>
