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

    // Confirms a change to the installed apps, asks for the update password unless it's known, and stays open
    // if the change fails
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

<dialog bind:this={dialog} class="modal modal-bottom sm:modal-middle" onclose={() => { change = null; typed = ''; }}
        oncancel={event => { if (running) event.preventDefault(); }}>
    {#if change}
        <form class="modal-box max-w-sm rounded-box border border-base-content/10 bg-base-100 p-0" onsubmit={confirm}>
            <div class="px-5 pt-5 pb-4 text-center">
                <h3 class="text-[1.0625rem] font-semibold">{change.title}</h3>
                <p class="mt-1 text-[0.875rem] leading-snug text-base-content/70">{change.message}</p>
                {#if change.details?.length}
                    <ul class="mt-3 grid gap-1 rounded-box bg-base-content/5 px-4 py-3 text-left text-[0.875rem]">
                        {#each change.details as detail}<li>{detail}</li>{/each}
                    </ul>
                {/if}
                {#if !catalogStore.password || error}
                    <input bind:value={typed} type="password" autocomplete="current-password" placeholder="Update password" aria-label="Update password"
                           class="mt-3 h-11 w-full rounded-box bg-base-content/5 px-4 outline-none" disabled={running}/>
                    <p class="mt-2 text-[0.8125rem] text-base-content/55">The one under Settings → Firmware.</p>
                {/if}
                {#if error}<p role="alert" class="mt-2 text-[0.875rem] text-error">{error}</p>{/if}
            </div>
            <div class="grid grid-cols-2 border-t border-base-content/10">
                <button type="button" class="pressable h-11 border-r border-base-content/10 text-primary disabled:opacity-40" disabled={running}
                        onclick={() => change = null}>
                    Cancel
                </button>
                <button type="submit" class="pressable h-11 font-semibold disabled:opacity-40 {change.destructive ? 'text-error' : 'text-primary'}"
                        disabled={running || (!typed && !catalogStore.password)}>
                    {running ? 'Working...' : change.confirmLabel}
                </button>
            </div>
        </form>
    {/if}
</dialog>
