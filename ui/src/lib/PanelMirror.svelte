<script lang="ts">
    import {watchPanel, type PanelFrame} from "$lib/mirror";
    import {drawPicture} from "$lib/picture";
    import {themeStore} from "$lib/services/theme.svelte";

    // The panel's picture, live. problem: why there's none, empty while it's only late
    let { live = $bindable(false), problem = $bindable('') }: { live?: boolean, problem?: string } = $props();

    let hidden = $state(document.hidden);
    let room = $state(0);
    let canvas: HTMLCanvasElement;
    let frame = $state.raw<PanelFrame | null>(null);

    // Asks the board for pictures only while somebody can see them
    $effect(() => {
        if (hidden) return;
        // Whatever is still on the canvas is old, such as after coming back to this tab
        live = false;
        problem = '';
        return watchPanel(next => {
            frame = next;
            live = true;
        }, reason => {
            live = false;
            problem = reason;
        });
    });

    $effect(() => {
        if (frame && room) drawPicture(canvas, frame, room, !themeStore.dark);
    });
</script>

<svelte:document onvisibilitychange={() => hidden = document.hidden}/>

<div class="rounded-lg bg-panel p-2">
    <div bind:clientWidth={room} class="flex aspect-2/1 items-center justify-center">
        <!-- svelte-ignore a11y_no_interactive_element_to_noninteractive_role (HTML allows any role here) -->
        <canvas bind:this={canvas} width="128" height="64" role="img" aria-label="Live picture of the panel"
                class="transition-opacity {live ? '' : frame ? 'opacity-30' : 'opacity-0'}"></canvas>
    </div>
</div>
