<script lang="ts">
    import type {Snippet} from "svelte";

    let { title, subtitle, actions }: { title: string, subtitle?: string, actions?: Snippet } = $props();
</script>

<header class="mb-5 flex items-center gap-3">
    <div class="min-w-0">
        <h1 class="truncate text-2xl font-semibold">{title}</h1>
        {#if subtitle}<p class="text-dim">{subtitle}</p>{/if}
    </div>
    {#if actions}<div class="ml-auto shrink-0">{@render actions()}</div>{/if}
</header>
