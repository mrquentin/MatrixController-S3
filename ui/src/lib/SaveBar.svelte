<script lang="ts">
    import {fade} from "svelte/transition";
    import {prefersReducedMotion} from "svelte/motion";
    import {busyStore} from "$lib/services/busy.svelte";
    import {FADE_MS} from "$lib/motion";
    import type {SettingsForm} from "$lib/services/form.svelte";
    import {onMount} from "svelte";
    import Icon from "$lib/Icon.svelte";
    import Alert from "$lib/Alert.svelte";

    // Save is only enabled when there is something valid to save, which includes settings the board applied
    // but couldn't save; Revert appears with unsaved edits
    let { form, valid = true, onSave }: {
        form: SettingsForm<any>,
        valid?: boolean,
        onSave: () => Promise<boolean>
    } = $props();

    let justSaved = $state(false);
    let dirty = $derived(form.dirty);
    let fadeMs = $derived(prefersReducedMotion.current ? 0 : FADE_MS);

    async function save() {
        justSaved = false;
        justSaved = await onSave();
    }

    $effect(() => {
        if (!justSaved) return;
        const timer = setTimeout(() => justSaved = false, 2000);
        return () => clearTimeout(timer);
    });

    // What can't be retried is only told once: a change that a restart lost
    onMount(() => () => { if (!form.retry) form.failure = null; });
</script>

<div class="grid gap-2">
    {#if form.failure}
        <div transition:fade={{ duration: fadeMs }}><Alert {...form.failure}/></div>
    {/if}
    <button class="btn btn-primary pressable h-12 rounded-box text-[1.0625rem] font-semibold shadow-none {justSaved && !dirty ? 'disabled:bg-success disabled:text-success-content' : 'disabled:bg-base-content/10 disabled:text-base-content/35'}"
            onclick={save} disabled={(!dirty && !form.retry) || form.outdated || !valid || busyStore.active}>
        {#if justSaved && !dirty}
            <span class="flex items-center gap-1.5" in:fade={{ duration: fadeMs }}>
                <Icon name="check" class="size-5" strokeWidth={2.5}/> Saved
            </span>
        {:else}
            Save changes
        {/if}
    </button>
    <button class="btn btn-ghost pressable h-10 rounded-box font-normal text-primary transition-opacity duration-200 {dirty ? 'opacity-100' : 'pointer-events-none opacity-0'}"
            onclick={() => form.revert()} tabindex={dirty ? 0 : -1} aria-hidden={!dirty}>
        Revert
    </button>
</div>
