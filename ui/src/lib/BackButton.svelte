<script lang="ts">
    import Icon from "$lib/Icon.svelte";

    let { label, onBack }: { label: string, onBack: () => void } = $props();
</script>

<button type="button" class="btn mb-4 pl-2.5" onclick={onBack}>
    <Icon name="back" class="size-4" strokeWidth={2}/> {label}
</button>
