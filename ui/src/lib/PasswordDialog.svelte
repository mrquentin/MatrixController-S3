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
    import {untrack} from "svelte";
    import {catalogStore} from "$lib/services/catalog.svelte";
    import {navigation} from "$lib/services/navigation.svelte";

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

    let open = $derived(!!change);
    $effect(() => {
        if (open) return untrack(() => navigation.openDialog(() => {
            if (running) return false;
            change = null;
            return true;
        }));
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

<dialog bind:this={dialog} class="modal" onclose={() => { change = null; typed = ''; }}
        oncancel={event => { if (running) event.preventDefault(); }}>
    {#if change}
        <form class="dialog-box" onsubmit={confirm}>
            <h3 class="text-lg font-semibold wrap-anywhere">{change.title}</h3>
            <p class="mt-1 text-sm text-dim">{change.message}</p>
            {#if change.details?.length}
                <ul class="mt-3 grid gap-1 rounded-field bg-fill px-3.5 py-3 text-sm">
                    {#each change.details as detail}<li>{detail}</li>{/each}
                </ul>
            {/if}
            {#if !catalogStore.password || error}
                <input bind:value={typed} type="password" autocomplete="current-password" placeholder="Update password" aria-label="Update password"
                       class="input mt-4" disabled={running}/>
                <p class="note mt-2">The one set under Settings → Firmware.</p>
            {/if}
            {#if error}<p role="alert" class="mt-2 text-sm text-error">{error}</p>{/if}
            <div class="dialog-actions">
                <button type="button" class="btn btn-large" disabled={running} onclick={() => change = null}>Cancel</button>
                <button type="submit" class="btn btn-large {change.destructive ? 'btn-destructive' : 'btn-primary'}"
                        aria-busy={running} disabled={running || (!typed && !catalogStore.password)}>
                    {#if running}<span class="spinner" aria-hidden="true"></span>{/if}
                    {running ? 'Working...' : change.confirmLabel}
                </button>
            </div>
        </form>
    {/if}
</dialog>
