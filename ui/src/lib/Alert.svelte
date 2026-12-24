<script lang="ts">
    import {busyStore} from "$lib/services/busy.svelte";
    import Icon from "$lib/Icon.svelte";

    let { title, message, onRetry }: { title: string, message: string, onRetry?: () => void } = $props();
</script>

<div role="alert" class="flex items-start gap-3 rounded-box bg-error/10 px-4 py-3 text-error">
    <Icon name="warning" class="mt-0.5 size-5 shrink-0"/>
    <div>
        <p class="font-semibold">{title}</p>
        <p class="text-[0.875rem] opacity-80">{message}</p>
        {#if onRetry}
            <button type="button" class="pressable mt-2 h-8 rounded-full bg-error/12 px-3.5 text-[0.8125rem] font-semibold disabled:opacity-40"
                    onclick={onRetry} disabled={busyStore.active}>
                Try again
            </button>
        {/if}
    </div>
</div>
