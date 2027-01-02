<script lang="ts" module>
    // Something that takes the update password: what it is, and what to do with it
    export interface Change {
        title: string;
        message: string;
        // Shown one below the other, e.g. what an app may do
        details?: string[];
        confirmLabel: string;
        destructive?: boolean;
        run: () => Promise<string | null>;
    }
</script>

<script lang="ts">
    import {catalogStore} from "$lib/services/catalog.svelte";

    // Confirms a change to the installed apps or the firmware, asks for the update password unless it's known,
    // and stays open if the change fails
    let { change = $bindable(null) }: { change: Change | null } = $props();

    let dialog: HTMLDialogElement;
    let typed = $state('');
    let running = $state(false);
    let error = $state<string | null>(null);

    $effect(() => {
        if (change && !dialog.open) {
            error = null;
            dialog.showModal();
        } else if (!change && dialog.open) dialog.close();
    });

    // The on-screen keyboard covers the page rather than shrinking it: stay in the part that's left
    $effect(() => {
        const viewport = window.visualViewport;
        if (!change || !viewport) return;
        const fit = () => {
            dialog.style.setProperty('--visible-height', `${viewport.height}px`);
            dialog.style.paddingTop = `${viewport.offsetTop}px`;
            dialog.style.paddingBottom = `${Math.max(0, window.innerHeight - viewport.height - viewport.offsetTop)}px`;
        };
        fit();
        viewport.addEventListener('resize', fit);
        viewport.addEventListener('scroll', fit);
        return () => {
            viewport.removeEventListener('resize', fit);
            viewport.removeEventListener('scroll', fit);
        };
    });

    async function confirm(event: Event) {
        event.preventDefault();
        if (!change || running) return;
        if (typed) catalogStore.tryPassword(typed);
        running = true;
        error = null;
        error = await change.run();
        running = false;
        typed = '';
        if (!error) change = null;
    }
</script>

<dialog bind:this={dialog} class="modal modal-middle" onclose={() => { change = null; typed = ''; }}
        oncancel={event => { if (running) event.preventDefault(); }}>
    {#if change}
        <form class="modal-box dialog-box" onsubmit={confirm}>
            <h3 class="text-[1.0625rem] font-semibold wrap-anywhere">{change.title}</h3>
            <p class="mt-1 text-[0.875rem] leading-snug text-base-content/70">{change.message}</p>
            {#if change.details?.length}
                <ul class="mt-3 grid gap-1 rounded-box bg-base-content/5 px-4 py-3 text-left text-[0.875rem]">
                    {#each change.details as detail}<li>{detail}</li>{/each}
                </ul>
            {/if}
            {#if !catalogStore.password || error}
                <!-- 16px text: iOS zooms in on fields with less -->
                <input bind:value={typed} type="password" autocomplete="current-password" placeholder="Update password" aria-label="Update password"
                       class="mt-4 h-12 w-full rounded-box border border-base-content/15 bg-base-content/5 px-4 text-base outline-none focus:border-primary" disabled={running}/>
                <p class="mt-2 text-[0.8125rem] text-base-content/55">The one set under Settings → Firmware.</p>
            {/if}
            {#if error}<p role="alert" class="mt-2 text-[0.875rem] text-error">{error}</p>{/if}
            <div class="dialog-actions">
                <button type="button" class="dialog-button" disabled={running} onclick={() => change = null}>Cancel</button>
                <button type="submit" class="dialog-button {change.destructive ? 'dialog-button-destructive' : 'dialog-button-primary'}"
                        aria-busy={running} disabled={running || (!typed && !catalogStore.password)}>
                    {#if running}<span class="loading loading-spinner loading-sm" aria-hidden="true"></span>{/if}
                    {running ? 'Working...' : change.confirmLabel}
                </button>
            </div>
        </form>
    {/if}
</dialog>
