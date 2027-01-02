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

<div class="flex flex-wrap gap-2">
    {#if form.failure}
        <div class="w-full" transition:fade={{ duration: fadeMs }}><Alert {...form.failure}/></div>
    {/if}
    <button class="btn btn-primary btn-large flex-1 lg:min-w-44 lg:flex-none {justSaved && !dirty ? 'text-success! opacity-100!' : ''}"
            onclick={save} disabled={(!dirty && !form.retry) || form.outdated || !valid || busyStore.active}>
        {#if justSaved && !dirty}
            <span class="flex items-center gap-1.5" in:fade={{ duration: fadeMs }}>
                <Icon name="check" class="size-5" strokeWidth={2.5}/> Saved
            </span>
        {:else}
            Save changes
        {/if}
    </button>
    <button class="btn btn-large {dirty ? '' : 'hidden'}"
            onclick={() => form.revert()} aria-hidden={!dirty}>
        Revert
    </button>
</div>
