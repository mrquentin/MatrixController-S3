<script lang="ts">
    import {ledPanel} from "./led";
    import {watchPanel, type PanelFrame} from "./mirror";

    let { title = "What the panel shows now" }: { title?: string } = $props();

    let open = $state(false);
    let hidden = $state(document.hidden);
    let live = $state(false);
    let problem = $state('');
    let canvas = $state<HTMLCanvasElement>();

    // Asks the board for pictures only while somebody can see them
    $effect(() => {
        if (!open || hidden || !canvas) return;
        const target = canvas;
        let show: ReturnType<typeof ledPanel> | undefined;
        // Whatever is still on the canvas is old, such as after coming back to this tab
        live = false;
        problem = '';
        return watchPanel((frame: PanelFrame) => {
            show ??= ledPanel(target, frame.width, frame.height);
            show(frame.rgb);
            live = true;
        }, reason => {
            live = false;
            problem = reason;
        });
    });
</script>

<svelte:document onvisibilitychange={() => hidden = document.hidden}/>

<section class="mb-8">
    <h2 class="section-header">Live view</h2>
    <div class="grouped">
        <button type="button" class="grouped-row pressable-row w-full text-left" aria-expanded={open} onclick={() => open = !open}>
            <span>{title}</span>
            <span class="row-value text-primary">{open ? 'Hide' : 'Show'}</span>
        </button>
        {#if open}
            <div class="bg-black p-3">
                <!-- svelte-ignore a11y_no_interactive_element_to_noninteractive_role (HTML allows any role here) -->
                <canvas bind:this={canvas} width="1280" height="640" role="img" aria-label="Live picture of the panel"
                        class="block w-full transition-opacity {live ? '' : 'opacity-30'}"></canvas>
                <p class="mt-2 text-center text-[0.8125rem] text-white/60" role="status">
                    {#if live}Live{:else if problem}{problem}. Trying again…{:else}Waiting for a picture…{/if}
                </p>
            </div>
        {/if}
    </div>
</section>
