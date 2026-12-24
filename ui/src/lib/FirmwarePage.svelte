<script lang="ts">
    import {apiRequest, errorDetails} from "$lib/api";
    import {busyStore} from "$lib/services/busy.svelte";
    import {ENDPOINTS, UPDATE_PASSWORD_HEADER} from "$lib/config";
    import {formatBytes} from "$lib/format";
    import {trackEdits} from "$lib/services/firmware.svelte";
    import {onMount} from "svelte";
    import {restartStore, type Moment} from "$lib/services/restart.svelte";
    import type {Failure} from "$lib/failures";
    import type {UpdateStatus} from "$lib/interfaces";
    import PageHeader from "$lib/PageHeader.svelte";
    import ConfirmDialog from "$lib/ConfirmDialog.svelte";
    import Icon from "$lib/Icon.svelte";
    import BackButton from "$lib/BackButton.svelte";
    import Alert from "$lib/Alert.svelte";

    // Firmware version, update password and installing updates. onInstalled runs once the board
    // has an update in and restarts into it
    let { status, failure, reload, onBack, onInstalled }: {
        status: UpdateStatus | null,
        // Why the status couldn't be loaded
        failure: Failure | null,
        reload: () => Promise<void>,
        onBack: () => void,
        // since: when the upload started, if this page did it
        onInstalled: (version: string | null, since?: Moment) => void
    } = $props();

    // Update password: a first one, or a new one replacing it
    let currentPassword = $state('');
    let newPassword = $state('');
    let showPasswords = $state(false);
    let passwordError = $state<string | null>(null);
    let passwordSaved = $state(false);
    let changingPassword = $state(false);
    let newPasswordValid = $derived(!!status && newPassword.length >= status.passwordMinLength
        && newPassword.length <= status.passwordMaxLength);

    // Installing: the password goes with every update request
    let password = $state('');
    let file = $state<File | null>(null);
    let fileInput = $state<HTMLInputElement>();
    let confirmUpload = $state(false);
    let confirmRelease = $state(false);
    let installError = $state<string | null>(null);
    let checkError = $state<string | null>(null);
    // 0-1 while this page is uploading a file
    let uploadProgress = $state<number | null>(null);

    onMount(() => trackEdits(() => !!(currentPassword || newPassword || password || file)));

    let fileProblem = $derived(!file ? null
        : !file.name.toLowerCase().endsWith('.bin') ? 'Pick the firmware.bin of a build'
        : status && file.size > status.maxSize ? 'This file is too large for the controller' : null);

    let running = $derived(status?.state === 'running');
    let releaseBusy = $derived(!!status?.release?.busy);
    let installing = $derived(uploadProgress !== null || running || (releaseBusy && status?.release?.job === 'install'));
    let canInstall = $derived(!!status?.passwordSet && password.length > 0 && !installing && status?.state !== 'installed');

    // Progress of updates the board runs itself (release downloads, PlatformIO) comes from polling
    let boardProgress = $derived(status && status.size > 0 ? status.written / status.size : null);
    let progress = $derived(uploadProgress ?? (running ? boardProgress : null));

    // Polls so progress and results show: often while the board is busy with an update or a release
    // check, now and then otherwise, which picks up uploads started from PlatformIO
    let polling = false;
    async function poll() {
        // A slow board isn't asked again before it has answered
        if (polling) return;
        polling = true;
        await reload();
        polling = false;
    }
    $effect(() => {
        const timer = setInterval(poll, running || releaseBusy ? 1000 : 5000);
        return () => clearInterval(timer);
    });

    let open = true;
    onMount(() => () => open = false);

    // Release installs and PlatformIO uploads finish on the board, this page just sees the result. It only
    // closes over an update that finished since it opened: the state may still be from before that
    let lastState: UpdateStatus['state'] | undefined;
    $effect(() => {
        if (!status || uploadProgress !== null) return;
        const before = lastState;
        lastState = status.state;
        if (status.state !== 'installed' || before === 'installed') return;
        onInstalled(status.source === 'release' ? status.release?.latest ?? null : null);
        if (before) onBack();
    });

    function formatAgo(seconds: number): string {
        if (seconds < 60) return 'Just now';
        if (seconds < 3600) return `${Math.floor(seconds / 60)} min ago`;
        if (seconds < 86400) return `${Math.floor(seconds / 3600)} h ago`;
        return `${Math.floor(seconds / 86400)} d ago`;
    }

    function formatDate(iso: string | undefined): string {
        if (!iso) return '';
        const date = new Date(iso);
        return isNaN(date.getTime()) ? '' : date.toLocaleDateString(undefined, { day: 'numeric', month: 'short', year: 'numeric' });
    }

    async function savePassword() {
        passwordError = null;
        passwordSaved = false;
        // The fields can be edited while this is under way
        const sent = { current: currentPassword, password: newPassword };
        const response = await busyStore.run(() => apiRequest<null>(ENDPOINTS.UPDATE_PASSWORD, "POST", sent));
        if (response.error) {
            passwordError = response.error;
            return;
        }
        // The new password is the one to install with from now on
        password = sent.password;
        if (currentPassword === sent.current) currentPassword = '';
        if (newPassword === sent.password) newPassword = '';
        changingPassword = !!(currentPassword || newPassword);
        passwordSaved = true;
        await reload();
    }

    function cancelPassword() {
        changingPassword = false;
        passwordError = null;
        currentPassword = newPassword = '';
    }

    // Asks before a long upload, which the board would otherwise only refuse at the end
    async function verifyPassword(): Promise<boolean> {
        const response = await apiRequest<null>(ENDPOINTS.UPDATE_VERIFY, "POST", undefined,
            { [UPDATE_PASSWORD_HEADER]: password });
        installError = response.error;
        return !response.error;
    }

    // XMLHttpRequest rather than fetch: only it reports upload progress
    function send(image: File): Promise<string | null> {
        return new Promise(resolve => {
            const request = new XMLHttpRequest();
            request.open('POST', ENDPOINTS.UPDATE);
            // Anything else (e.g. a form encoding) the board would try to parse instead of flashing
            request.setRequestHeader('Content-Type', 'application/octet-stream');
            request.setRequestHeader(UPDATE_PASSWORD_HEADER, password);
            request.upload.onprogress = event => {
                if (event.lengthComputable) uploadProgress = event.loaded / event.total;
            };
            request.onload = () => resolve(request.status === 200 ? null : errorDetails(request.responseText, request.status));
            request.onerror = () => resolve('The upload was interrupted');
            request.send(image);
        });
    }

    async function upload() {
        if (!file) return;
        installError = null;
        if (!await busyStore.run(verifyPassword)) return;

        uploadProgress = 0;
        const since = { at: Date.now() };
        const error = await busyStore.run(() => send(file!));
        uploadProgress = null;
        if (error) {
            installError = error;
            await reload();
            return;
        }
        lastState = 'installed';
        onInstalled(null, since);
        if (open) onBack();
    }

    // Opening the page looks for a new release, unless the board checked a moment ago
    const RECHECK_AFTER_SECONDS = 10 * 60;
    let checkedOnOpen = false;
    $effect(() => {
        const release = status?.release;
        if (checkedOnOpen || !release) return;
        checkedOnOpen = true;
        const stale = release.checkedSecondsAgo === undefined || release.checkedSecondsAgo > RECHECK_AFTER_SECONDS;
        if (stale && !release.busy) checkRelease();
    });

    async function checkRelease() {
        checkError = null;
        const response = await busyStore.run(() => apiRequest<null>(ENDPOINTS.RELEASE_CHECK, "POST"));
        checkError = response.error;
        await reload();
    }

    async function installRelease() {
        installError = null;
        const response = await busyStore.run(() => apiRequest<null>(ENDPOINTS.RELEASE_INSTALL, "POST", undefined,
            { [UPDATE_PASSWORD_HEADER]: password }));
        if (response.error) installError = response.error;
        await reload();
    }

    function pickFile(event: Event) {
        file = (event.currentTarget as HTMLInputElement).files?.[0] ?? null;
        installError = null;
    }
</script>

<BackButton label="Settings" {onBack}/>

<PageHeader title="Firmware" subtitle={status ? `Version ${status.version}` : undefined}/>

<!-- The board may be too busy to answer during an upload, which tells by itself if it fails -->
{#if failure && uploadProgress === null && !restartStore.away}
    <div class="mb-6"><Alert {...failure} onAction={() => busyStore.run(reload)}/></div>
{:else if !status}
    <p class="text-base-content/55">Loading...</p>
{/if}

{#if status}
<div class="grid gap-8">

    {#if status.rolledBack}
        <div role="status" class="flex items-start gap-3 rounded-box bg-warning/15 px-4 py-3">
            <Icon name="warning" class="mt-0.5 size-5 shrink-0 text-warning"/>
            <div>
                <p class="font-semibold">The last update was undone</p>
                <p class="text-[0.875rem] text-base-content/70">It didn't start up properly, so the controller went back to this version.</p>
            </div>
        </div>
    {/if}

    <section>
        <h2 class="section-header">Installed</h2>
        <div class="grouped">
            <div class="grouped-row">
                <span>Version</span>
                <span class="row-value select-text">{status.version}</span>
            </div>
            <div class="grouped-row">
                <span>App slot</span>
                <span class="row-value">{status.slot}</span>
            </div>
        </div>
        {#if status.onProbation}
            <p class="section-footer">Just updated: if this version crashes or loses power in its first {status.probationSeconds} seconds, the controller goes back to the previous one.</p>
        {/if}
    </section>

    <section>
        <h2 class="section-header">Update password</h2>
        {#if status.passwordSet && !changingPassword}
            <div class="grouped">
                <div class="grouped-row">
                    <span>Password</span>
                    <span class="row-value">{passwordSaved ? 'Saved' : 'Set'}</span>
                </div>
                <button type="button" class="grouped-row pressable-row text-primary" onclick={() => { changingPassword = true; passwordSaved = false; }}>
                    Change password
                </button>
            </div>
        {:else}
            <div class="grouped">
                {#if status.passwordSet}
                    <label class="grouped-row cursor-text">
                        <span class="w-24 shrink-0">Current</span>
                        <input bind:value={currentPassword} type={showPasswords ? 'text' : 'password'} autocomplete="current-password"
                               class="min-w-0 flex-1 bg-transparent outline-none" placeholder="Current password"/>
                    </label>
                {/if}
                <label class="grouped-row cursor-text">
                    <span class="w-24 shrink-0">{status.passwordSet ? 'New' : 'Password'}</span>
                    <input bind:value={newPassword} type={showPasswords ? 'text' : 'password'} maxlength={status.passwordMaxLength}
                           autocomplete="new-password" class="min-w-0 flex-1 bg-transparent outline-none"
                           placeholder="{status.passwordMinLength} characters or more"/>
                    <button type="button" class="shrink-0 text-[0.8125rem] text-primary" onclick={() => showPasswords = !showPasswords}>
                        {showPasswords ? 'Hide' : 'Show'}
                    </button>
                </label>
                <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40"
                        disabled={!newPasswordValid || (status.passwordSet && !currentPassword) || busyStore.active} onclick={savePassword}>
                    {status.passwordSet ? 'Change password' : 'Set password'}
                </button>
                {#if status.passwordSet}
                    <button type="button" class="grouped-row pressable-row" onclick={cancelPassword}>
                        Cancel
                    </button>
                {/if}
            </div>
        {/if}
        {#if passwordError}
            <p role="alert" class="section-footer text-error!">{passwordError}</p>
        {:else if !status.passwordSet}
            <p class="section-footer">Updates are refused until a password is set. Anyone on your network who knows it can replace the firmware.</p>
        {:else}
            <p class="section-footer">Needed for every update, including flashing from PlatformIO over WiFi. Forgotten? Erasing the flash over USB clears it, along with the WiFi settings.</p>
        {/if}
    </section>

    {#if status.release}
        {@const release = status.release}
        <section>
            <h2 class="section-header">Updates</h2>
            <div class="grouped">
                <div class="grouped-row">
                    <span class="shrink-0">Latest</span>
                    <span class="row-value truncate">
                        {release.latest ? `${release.latest}${release.publishedAt ? `, ${formatDate(release.publishedAt)}` : ''}` : '—'}
                    </span>
                    {#if release.updateAvailable}
                        <span class="badge badge-primary badge-sm shrink-0">New</span>
                    {/if}
                </div>
                <div class="grouped-row">
                    <span class="shrink-0">Checked</span>
                    <span class="row-value">
                        {releaseBusy && release.job === 'check' ? 'Checking...' : release.checkedSecondsAgo !== undefined ? formatAgo(release.checkedSecondsAgo) : 'Not yet'}
                    </span>
                </div>
                <button type="button" class="grouped-row pressable-row text-primary disabled:opacity-40"
                        disabled={releaseBusy || installing} onclick={checkRelease}>
                    Check now
                </button>
                {#if release.updateAvailable && status.passwordSet}
                    <label class="grouped-row cursor-text">
                        <span class="w-24 shrink-0">Password</span>
                        <input bind:value={password} type="password" autocomplete="current-password"
                               class="min-w-0 flex-1 bg-transparent outline-none" placeholder="Update password"/>
                    </label>
                    <button type="button" class="grouped-row pressable-row font-semibold text-primary disabled:opacity-40"
                            disabled={!canInstall || releaseBusy} onclick={() => confirmRelease = true}>
                        Install {release.latest}
                    </button>
                {/if}
            </div>
            {#if checkError || release.error}
                <p role="alert" class="section-footer text-error!">{checkError ? `Couldn't check for updates: ${checkError}` : release.error}</p>
            {:else if release.updateAvailable && !status.passwordSet}
                <p class="section-footer">{release.latest} is available. Set an update password above to install it.</p>
            {:else if release.updateAvailable}
                <p class="section-footer">Downloads the release from GitHub and restarts into it. Your settings and WiFi are kept.</p>
            {:else if release.latest}
                <p class="section-footer">Up to date. The controller also checks by itself every {release.checkIntervalHours} hours.</p>
            {:else}
                <p class="section-footer">Looks for new releases of {release.repo} on GitHub, by itself every {release.checkIntervalHours} hours too.</p>
            {/if}
        </section>
    {/if}

    {#if status.passwordSet}
        <section>
            <h2 class="section-header">Install from a file</h2>
            <div class="grouped">
                <label class="grouped-row cursor-text">
                    <span class="w-24 shrink-0">Password</span>
                    <input bind:value={password} type="password" autocomplete="current-password"
                           class="min-w-0 flex-1 bg-transparent outline-none" placeholder="Update password"/>
                </label>
                <button type="button" class="grouped-row pressable-row" disabled={installing} onclick={() => fileInput?.click()}>
                    <span class="shrink-0">File</span>
                    <span class="row-value truncate">{file ? `${file.name}, ${formatBytes(file.size)}` : 'Choose...'}</span>
                    <Icon name="chevron" class="size-4 shrink-0 text-base-content/30" strokeWidth={2.5}/>
                </button>
                <input bind:this={fileInput} type="file" accept=".bin,application/octet-stream" class="hidden" onchange={pickFile}/>
            </div>
            {#if fileProblem}
                <p class="section-footer text-error!">{fileProblem}</p>
            {:else}
                <p class="section-footer">The firmware.bin from a build, in .pio/build/adafruit_matrixportal_esp32s3. Your settings and WiFi are kept.</p>
            {/if}
        </section>

        {#if progress !== null || installing}
            <section aria-live="polite">
                <div class="mb-2 flex items-center text-[0.9375rem]">
                    <span>{status.source === 'release' ? 'Downloading and installing' : status.source === 'network' ? 'Flashing from PlatformIO' : 'Uploading'}</span>
                    {#if progress !== null}<span class="ml-auto tabular-nums text-base-content/55">{Math.round(progress * 100)}%</span>{/if}
                </div>
                <progress class="progress progress-primary w-full" value={progress !== null ? progress * 100 : undefined} max="100"></progress>
                <p class="section-footer">Keep the controller powered. The panel shows the progress too.</p>
            </section>
        {/if}

        <button class="btn btn-primary pressable h-12 rounded-box text-[1.0625rem] font-semibold shadow-none disabled:bg-base-content/10 disabled:text-base-content/35"
                disabled={!canInstall || !file || !!fileProblem || busyStore.active} onclick={() => confirmUpload = true}>
            Install file
        </button>

    {/if}

    {#if installError || (status.state === 'failed' && status.error)}
        <Alert title="Update not installed" message="{installError ?? status.error}. {!installError && status.files && status.written > 0
            ? 'The file system was only partly written: upload it again from PlatformIO.'
            : `The controller carries on with version ${status.version}.`}"/>
    {/if}

    <section>
        <h2 class="section-header">PlatformIO over WiFi</h2>
        <div class="grouped">
            <div class="grouped-row">
                <span>Status</span>
                <span class="row-value">{status.networkUpload.listening ? `Listening on port ${status.networkUpload.port}` : 'Off'}</span>
            </div>
        </div>
        {#if !status.networkUpload.listening}
            <p class="section-footer">Starts once an update password is set.</p>
        {:else if status.networkUpload.restartNeeded}
            <p class="section-footer">Still uses the previous password until the controller restarts.</p>
        {:else}
            <p class="section-footer">Run <code>pio run -e ota -t upload</code> with the update password in MATRIX_UPDATE_PASSWORD.</p>
        {/if}
    </section>

</div>
{/if}

<ConfirmDialog bind:open={confirmUpload} title="Install {file?.name ?? 'this file'}?"
               message="The controller restarts into the new firmware. If it doesn't start properly, it goes back to version {status?.version}."
               confirmLabel="Install" onConfirm={upload}/>

<ConfirmDialog bind:open={confirmRelease} title="Install {status?.release?.latest ?? 'the latest release'}?"
               message="The controller downloads it from GitHub, then restarts into it. If it doesn't start properly, it goes back to version {status?.version}."
               confirmLabel="Install" onConfirm={installRelease}/>
