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

<div role={info ? undefined : 'alert'} class="flex items-start gap-3 rounded-box border px-4 py-3 {info ? 'border-primary/40 bg-soft' : 'border-error/40 bg-error/10'}">
    <Icon name={info ? 'refresh' : 'warning'} class="mt-0.5 size-5 shrink-0 {info ? 'text-primary' : 'text-error'}"/>
    <div>
        <p class="font-semibold">{title}</p>
        <p class="text-sm">{message}</p>
        {#if onAction}
            <button type="button" class="btn mt-2.5"
                    onclick={onAction} disabled={busyStore.active}>
                {action}
            </button>
        {/if}
    </div>
</div>
