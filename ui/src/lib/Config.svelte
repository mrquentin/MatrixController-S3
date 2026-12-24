<script lang="ts">
    import {apiRequest, type ApiResponse} from "$lib/api";
    import {keepEdits, requestFailure, saveFailure, settleForm, type Failure} from "$lib/failures";
    import {askBoard, checkVersion, waitForBoard} from "$lib/restart";
    import type {ConfigState, OrientationMode, SystemConfig, UpdateStatus, WifiState} from "$lib/interfaces";
    import Alert from "$lib/Alert.svelte";
    import {busyStore} from "$lib/services/busy.svelte";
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
    import {onMount, untrack} from "svelte";
    import {push} from "$lib/motion";
    import {splitLabel} from "$lib/format";

    let { config, failure, reload }: {
        config: ConfigState | null,
        // Why the settings couldn't be loaded
        failure: Failure | null,
        // saved: settings the board just accepted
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
    let restarting = $state<{ title: string, message: string } | null>(null);
    // The controller didn't come back from a restart in time
    let missing = $state(false);
    let actionFailure = $state<Failure | null>(null);

    async function loadWifi() {
        const response = await apiRequest<WifiState>(ENDPOINTS.WIFI);
        if (response.data) wifi = response.data;
        wifiFailure = requestFailure(response, "Couldn't load the WiFi settings");
    }

    let updateStatus = $state<UpdateStatus | null>(null);
    let updateFailure = $state<Failure | null>(null);

    async function loadUpdate() {
        const response = await apiRequest<UpdateStatus>(ENDPOINTS.UPDATE);
        if (response.data) {
            updateStatus = response.data;
            checkVersion(response.data.version);
        }
        updateFailure = requestFailure(response, "Couldn't load the firmware details");
    }

    async function loadAll() {
        await busyStore.run(() => Promise.all([reload(), loadWifi(), loadUpdate()]));
    }

    onMount(() => {
        loadWifi();
        loadUpdate();
    });

    function show(page: typeof subpage) {
        subpage = page;
        // Updates end in a restart
        if (page === 'firmware') noteStart();
        window.scrollTo({ top: 0 });
    }

    // When the controller last started, to tell once it has restarted
    let startedAt: number | undefined;

    async function noteStart() {
        startedAt = (await askBoard())?.startedAt ?? startedAt;
    }

    // Asks the controller for something that ends in a restart. When it is expected back on this
    // address, waits for it and picks its settings up again
    async function restartWith(url: string, body: object | undefined,
                               notice: { title: string, message: string }, comesBack: boolean) {
        actionFailure = null;
        const response = await busyStore.run(async () => {
            await noteStart();
            return apiRequest<null>(url, "POST", body);
        });
        if (response.error) {
            actionFailure = requestFailure(response, "The controller didn't restart");
            return;
        }
        expectRestart(notice, comesBack);
    }

    function expectRestart(notice: { title: string, message: string }, comesBack: boolean) {
        restarting = notice;
        missing = false;
        // The notice is at the top, the buttons that restart are at the bottom
        window.scrollTo({ top: 0 });
        // Give it time to actually go down before asking
        if (comesBack) setTimeout(() => waitForRestart(startedAt), 5000);
    }

    async function waitForRestart(startedAt?: number) {
        const version = await waitForBoard(startedAt);
        // Keeps the notice up while the page reloads
        if (version !== null && checkVersion(version)) return;
        restarting = null;
        missing = version === null;
        if (!missing) await loadAll();
    }

    function lookAgain() {
        missing = false;
        restarting = { title: 'Looking for the controller', message: 'This page picks it up again once it is back.' };
        waitForRestart();
    }

    function joinWifi(ssid: string, password: string) {
        // Back to Settings, where the restart notice shows
        show(null);
        restartWith(ENDPOINTS.WIFI, { ssid, password }, {
            title: `Joining ${ssid}`,
            message: `The controller is restarting. If it ends up on another network or address, reopen this page at ${address}. If it can't join, the panel shows its setup network instead.`
        }, true);
    }

    function forgetWifi() {
        restartWith(ENDPOINTS.WIFI_FORGET, undefined, {
            title: 'WiFi forgotten',
            message: 'The controller is restarting in setup mode. Join the network shown on the panel to set up WiFi again.'
        }, false);
    }

    // The board restarts by itself once an update is in
    function updateInstalled(version: string | null) {
        show(null);
        expectRestart({
            title: version ? `Installing ${version}` : 'Update installed',
            message: 'The controller is restarting into the new firmware. This page picks it up again once it is back.'
        }, true);
    }

    function restart() {
        restartWith(ENDPOINTS.RESTART, undefined, {
            title: 'Restarting',
            message: 'This page picks the controller up again once it is back.'
        }, true);
    }

    function copy(source: SystemConfig | null | undefined): SystemConfig | null {
        return source ? JSON.parse(JSON.stringify(source)) : null;
    }

    let limits = $derived(config?.limits);
    // svelte-ignore state_referenced_locally
    let modifiedConfig = $state<SystemConfig | null>(copy(config?.config));

    // The device's values the form was last brought in line with
    // svelte-ignore state_referenced_locally
    let baseline = copy(config?.config);

    // Pick up the device's values whenever they (re)load, e.g. if this page opened before the first fetch
    // finished, but keep what was edited here
    $effect(() => {
        const board = copy(config?.config);
        if (!board) return;
        const typed = untrack(() => modifiedConfig);
        modifiedConfig = typed && baseline ? keepEdits(typed, baseline, board) : board;
        baseline = copy(board);
    });

    let notSaved = $state<Failure | null>(null);

    let dirty = $derived(JSON.stringify(modifiedConfig) !== JSON.stringify(config?.config ?? null));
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

    async function save(): Promise<boolean> {
        notSaved = null;
        const before = copy(config?.config);
        const sent = copy(modifiedConfig);
        if (!before || !sent) return false;
        return busyStore.run(async () => {
            const response = await apiRequest<null>(ENDPOINTS.SYSTEM_CONFIG, "POST", sent);
            const current = await reload(response.error ? undefined : sent);
            if (current.data && modifiedConfig) {
                modifiedConfig = settleForm(response, modifiedConfig, sent, before, current.data.config);
            }
            if (response.error) notSaved = saveFailure(response, current);
            return !response.error;
        });
    }

    function revert() {
        modifiedConfig = copy(config?.config);
        notSaved = null;
    }
</script>

{#if subpage === 'wifi'}
    <div in:push={{ direction: 1 }}>
        <WifiPage current={wifiSsid ?? ''} {address} onBack={() => show(null)} onJoin={joinWifi}/>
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

        {#if missing}
            <div class="mb-6">
                <Alert title="The controller hasn't come back" onRetry={lookAgain}
                       message="Check what the panel shows. If it's on another network or address now, reopen this page at {address}."/>
            </div>
        {:else if loadFailure && !restarting}
            <div class="mb-6"><Alert {...loadFailure} onRetry={loadAll}/></div>
        {/if}

        {#if restarting}
            <div role="status" class="mb-6 flex items-start gap-3 rounded-box bg-primary/10 px-4 py-3 text-primary">
                <Icon name="power" class="mt-0.5 size-5 shrink-0"/>
                <div>
                    <p class="font-semibold">{restarting.title}</p>
                    <p class="text-[0.875rem] text-base-content/70">{restarting.message}</p>
                </div>
            </div>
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

            <SaveBar {dirty} failure={notSaved} onSave={save} onRevert={revert}/>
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
                            disabled={!!restarting} onclick={() => show('wifi')}>
                        <span>Change network</span>
                        <Icon name="chevron" class="ml-auto size-4 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                    <button type="button" class="grouped-row pressable-row text-error disabled:opacity-40"
                            disabled={!!restarting} onclick={() => confirmForget = true}>
                        Forget network
                    </button>
                </div>
                <p class="section-footer">Forgetting the network restarts the controller in setup mode, with its own WiFi network shown on the panel.</p>
            </section>

            <section>
                <h2 class="section-header">Device</h2>
                <div class="grouped">
                    <button type="button" class="grouped-row pressable-row disabled:opacity-40"
                            disabled={!!restarting} onclick={() => show('firmware')}>
                        <span class="shrink-0">Firmware</span>
                        <span class="row-value truncate">{updateStatus?.version ?? '—'}</span>
                        {#if updateStatus?.release?.updateAvailable}
                            <span class="badge badge-primary badge-sm shrink-0">Update available</span>
                        {/if}
                        {#if updateStatus?.rolledBack}<Icon name="warning" class="size-4 shrink-0 text-warning"/>{/if}
                        <Icon name="chevron" class="size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                    </button>
                    <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40"
                            disabled={!!restarting} onclick={() => confirmRestart = true}>
                        Restart controller
                    </button>
                </div>
                {#if actionFailure}
                    <p class="section-footer text-error!">{actionFailure.title}: {actionFailure.message}</p>
                {/if}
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
