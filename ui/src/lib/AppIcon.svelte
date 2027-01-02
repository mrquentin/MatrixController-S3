<script lang="ts">
    import Icon, {isIcon} from "$lib/Icon.svelte";

    // An app's icon. What a package names that this page doesn't have gets a generic one
    let { icon = 'clock' }: { icon?: string } = $props();
</script>

<Icon name={isIcon(icon) ? icon : 'overview'} class="size-6 shrink-0"/>
