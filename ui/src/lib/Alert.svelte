<script lang="ts">
    import {busyStore} from "$lib/services/busy.svelte";
    import Icon from "$lib/Icon.svelte";

    // info: news rather than something that went wrong. Belongs inside a role="status" that is always there
    let { title, message, info = false, action = 'Try again', onAction }: {
        title: string,
        message: string,
        info?: boolean,
        action?: string,
        onAction?: () => void
    } = $props();
</script>

<div role={info ? undefined : 'alert'} class="flex items-start gap-3 rounded-box px-4 py-3 {info ? 'bg-primary/10 text-primary' : 'bg-error/10 text-error'}">
    <Icon name={info ? 'refresh' : 'warning'} class="mt-0.5 size-5 shrink-0"/>
    <div>
        <p class="font-semibold">{title}</p>
        <p class="text-[0.875rem] {info ? 'text-base-content/70' : 'opacity-80'}">{message}</p>
        {#if onAction}
            <button type="button" class="pressable mt-2 h-8 rounded-full bg-current/12 px-3.5 text-[0.8125rem] font-semibold disabled:opacity-40"
                    onclick={onAction} disabled={busyStore.active}>
                {action}
            </button>
        {/if}
    </div>
</div>
