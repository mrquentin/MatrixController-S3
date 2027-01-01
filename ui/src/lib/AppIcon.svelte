<script lang="ts">
    import Icon, {isIcon} from "$lib/Icon.svelte";

    // An app's tile. What a package names that this page doesn't have gets a generic one
    let { icon, tint }: { icon: string, tint: string } = $props();
</script>

<span class="flex size-8 shrink-0 items-center justify-center rounded-[0.5rem] text-white"
      style:background-color={/^#[0-9a-f]{6}$/i.test(tint) ? tint : '#8e8e93'}>
    <Icon name={isIcon(icon) ? icon : 'overview'} class="size-5" strokeWidth={2}/>
</span>
