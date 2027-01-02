<script lang="ts" generics="T extends string | number">
    let { options, value = $bindable(), label }: {
        options: { value: T, label: string }[],
        value: T,
        label: string
    } = $props();

    let index = $derived(Math.max(0, options.findIndex(o => o.value === value)));

    function onkeydown(e: KeyboardEvent) {
        const step = e.key === 'ArrowRight' || e.key === 'ArrowDown' ? 1
            : e.key === 'ArrowLeft' || e.key === 'ArrowUp' ? -1 : 0;
        if (!step) return;
        e.preventDefault();
        const next = (index + step + options.length) % options.length;
        value = options[next].value;
        ((e.currentTarget as HTMLElement).children[next] as HTMLElement)?.focus();
    }
</script>

<div role="radiogroup" aria-label={label} tabindex="-1" {onkeydown} class="ml-auto flex flex-wrap justify-end gap-1">
    {#each options as option, i (option.value)}
        <button type="button" role="radio" aria-checked={i === index} tabindex={i === index ? 0 : -1}
                class="min-h-9 rounded-lg border px-2.5 text-sm font-medium {i === index ? 'border-primary bg-soft text-primary' : 'border-transparent bg-fill'}"
                onclick={() => value = option.value}>
            {option.label}
        </button>
    {/each}
</div>
